# inference-router

[![CI](https://github.com/maurosimoes78/inference-router/actions/workflows/ci.yml/badge.svg)](https://github.com/maurosimoes78/inference-router/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A small C++ proxy that sits in front of local, OpenAI-compatible inference servers
(llama.cpp, vLLM, Ollama, LM Studio, …) and does two things:

1. **Routes each prompt to the right model.** Simple prompts go to a small, fast model;
   demanding ones (reasoning, code, long context, large outputs) go to a bigger one.
   When the GPU is under pressure (VRAM nearly full or running hot) every request that does
   not pin a model is sent to the light one until it recovers.
2. **Measures what is happening, live.** Latency, time to first token, tokens per second,
   VRAM, temperature, utilisation and power — exposed as JSON, as a Server-Sent Events
   stream, as a Prometheus endpoint, and in a React dashboard.

![Dashboard](docs/dashboard.png)

*The dashboard during a load test against the bundled fake backends, with the simulated GPU.*

I built it because running two local models side by side is cheap, but deciding by hand
which one answers each request is not — and without numbers it is impossible to tell
whether the small model is actually saving anything.

## Highlights

- **Drop-in endpoint**: clients keep talking to `/v1/chat/completions` and `/v1/completions`;
  streaming (SSE) is relayed event by event. Use `"model": "auto"` to let the router decide,
  or name a backend to pin it.
- **Pluggable complexity heuristic** (Strategy) and a **chain of routing policies**
  (Chain of Responsibility) that you configure, not code.
- **Real GPU telemetry through NVML**, loaded at run time: no CUDA toolkit or `nvml.h` is needed
  to build, and the router still runs — with a simulated or empty GPU — on machines without
  an NVIDIA driver.
- **Honest throughput**: for streamed requests tokens/s is the decode speed between the first
  and the last generated delta (content, reasoning or tool calls), scaled by the exact usage when
  the upstream reports it; only `model` is changed in the forwarded body (the JSON is
  re-serialised).
- **Observability built in**: `/metrics` (Prometheus), `/api/metrics` (JSON), `/api/events` (SSE).
- **Fake upstreams** so the whole thing can be demoed and tested without downloading a model.

## Architecture

```mermaid
flowchart LR
    client([Client / SDK]) -->|/v1/chat/completions| server

    subgraph router [inference-router]
        server[ProxyServer<br/><i>Facade, PIMPL</i>] --> service[InferenceService]
        service --> r[Router<br/><i>Facade</i>]
        r --> est[ComplexityEstimator<br/><i>Strategy</i>]
        r --> chain[RoutingPolicy chain<br/><i>Chain of Responsibility</i>]
        r --> reg[BackendRegistry]
        r -.latest sample.-> sampler
        service --> up[HttplibUpstream<br/><i>Adapter of the UpstreamClient port</i>]
        service -->|RequestRecord| hub[MetricsHub<br/><i>Observer subject</i>]
        sampler[TelemetrySampler] -->|GpuSample| hub
        sampler --> tel[GpuTelemetry<br/><i>Strategy</i>]
        tel --> nvml[NvmlTelemetry<br/><i>Adapter, RAII, PIMPL</i>]
        tel --> mock[SimulatedTelemetry]
        tel --> none[NullTelemetry<br/><i>Null Object</i>]
        hub --> rolling[RollingMetrics]
        hub --> log[LogObserver]
        rolling --> exp[JSON / Prometheus exporters]
    end

    up --> light[(light model<br/>llama.cpp :8081)]
    up --> heavy[(heavy model<br/>llama.cpp :8082)]
    exp --> server
    server -->|/api/events| dash[React dashboard]
    server -->|/metrics| prom[(Prometheus)]
```

### Request flow

1. `ProxyServer` parses the body and hands it to `InferenceService::prepare`, which turns it into a
   provider-neutral `ChatRequest` and asks the `Router` for a decision.
2. The `Router` scores the prompt with the configured `ComplexityEstimator`, reads the latest GPU
   sample and runs the policy chain:

   | Order | Policy | Decides when | Result |
   |---|---|---|---|
   | 1 | `PinnedModelPolicy` | `model` names a configured backend (or its upstream model id) | that backend |
   | 2 | `GpuPressurePolicy` | VRAM ≥ `max_vram_ratio` or temperature ≥ `max_temperature_c` | light tier |
   | 3 | `ComplexityThresholdPolicy` | always | heavy if score ≥ threshold, else light |
   | 4 | `FallbackPolicy` | always (safety net) | light tier |

3. The body is forwarded with only `model` rewritten to the backend's model id. Streamed responses
   are relayed as they arrive while a `TokenMeter` parses the SSE frames to time the first and last
   token and count them. An upstream error (non-2xx, unreachable or a stream cut short) on a streamed
   request becomes a final SSE data frame carrying an OpenAI error object, since the 200
   headers are already on the wire.
4. A `RequestRecord` is published to the `MetricsHub`, which fans it out to the observers
   (`RollingMetrics` for the API and dashboard, `LogObserver` for the console).

Every routed completion response (including a 502 from the backend) carries the decision in headers:

```
X-Router-Backend: heavy
X-Router-Tier: heavy
X-Router-Reason: complexity 0.62 >= 0.30
X-Router-Complexity: 0.620
```

### Design notes

| Seam | Pattern / principle | Why |
|---|---|---|
| `ComplexityEstimator` → `HeuristicEstimator`, `LengthEstimator` | Strategy + Simple Factory (`make_estimator`) | swap the scoring without touching routing; a classifier model would be one more class |
| `RoutingPolicy` + `PolicyChainBuilder` | Chain of Responsibility, Template Method (`route` around `handle`), Builder | policies are independent, ordered, and assembled from configuration |
| `MetricsHub` / `MetricsObserver` | Observer | producers (requests, GPU sampler) know nothing about consumers (aggregator, log, future exporters) |
| `GpuTelemetry` → NVML / mock / none | Strategy, Adapter, Null Object, Simple Factory (`make_telemetry`) | the router and the sampler never know where readings come from |
| `UpstreamClient` → `HttplibUpstream` | Adapter (port) | the application service is testable with an in-memory upstream |
| `ProxyServer`, `FakeUpstreamServer` | Facade + PIMPL | cpp-httplib stays out of the library's public headers |
| `NvmlTelemetry` | Adapter + PIMPL | device handles and the library lifetime stay behind the PIMPL; the NVML function table is a plain struct so tests can fake the driver |
| `PrometheusWriter` | Builder | assembles the exposition text family by family |
| `run_cli` (apps) | Execute Around | the three executables share argument parsing, `--help` and error handling |
| `SharedLibrary`, `NvmlTelemetry`, `TelemetrySampler`, `BackgroundListener` | RAII | libraries are unloaded, NVML is shut down and threads are joined on every path |
| `MetricsSnapshotSource`, `GpuSnapshotSource` | Interface Segregation | the HTTP layer and the router only see the read side they need |
| `apps/router_main.cpp` | Composition root | picks the configured strategies, adapters and observers and wires them; the policy chain comes from the routing module's `build_policy_chain` factory |

The NVML API is declared locally (`include/ir/telemetry/nvml_api.hpp`) as an ABI-compatible
function table, resolved with `LoadLibrary`/`dlopen` from the driver's `nvml.dll` /
`libnvidia-ml.so.1`. Tests fill the same table with fakes, so the adapter logic (unit
conversion, per-device error tolerance, init/shutdown pairing) is covered without a GPU, and a
separate test exercises the real driver when one is present.

## Quick start

### Requirements

- CMake ≥ 3.25 and a C++20 compiler with `std::jthread` (MSVC 2022, GCC 11+, or Clang 18+ /
  Clang with libstdc++)
- Node.js 20+ for the dashboard
- Optional: an NVIDIA driver for real GPU telemetry

Dependencies ([cpp-httplib](https://github.com/yhirose/cpp-httplib),
[nlohmann/json](https://github.com/nlohmann/json), [GoogleTest](https://github.com/google/googletest))
are pinned and fetched by CMake.

### Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure

cd dashboard
npm ci
npm test
npm run build        # outputs dashboard/dist
```

### Run the demo (no model needed)

```bash
scripts/demo.sh build                     # Linux
scripts\demo.ps1 -BuildDir build          # Windows
```

This starts two fake upstreams (a fast "light" model on `:9001` and a slower "heavy" one on
`:9002`), the router on `:8080` and the load generator. When `dashboard/dist` exists (run
`npm run build` first) the router also serves the dashboard at <http://127.0.0.1:8080/>.
Set `TELEMETRY=mock` (or `-Telemetry mock`) to force the simulated GPU, or `mock-stress` for a
simulated GPU that periodically crosses the pressure limits, so `gpu-pressure` decisions show up.

Or by hand:

```bash
./build/apps/fake-upstream --port 9001 --model light-model --tps 120 --ttft-ms 40 &
./build/apps/fake-upstream --port 9002 --model heavy-model --tps 35 --ttft-ms 250 &
./build/apps/inference-router --config config/router.example.json --dashboard dashboard/dist &

curl -s http://127.0.0.1:8080/v1/chat/completions \
  -H 'Content-Type: application/json' \
  -d '{"model":"auto","messages":[{"role":"user","content":"Hi!"}]}' -D - -o /dev/null
```

### With real models (llama.cpp)

```bash
llama-server -m qwen2.5-1.5b-instruct-q4_k_m.gguf --port 8081 -ngl 99
llama-server -m qwen2.5-14b-instruct-q4_k_m.gguf  --port 8082 -ngl 99
./build/apps/inference-router --config config/router.llamacpp.json --dashboard dashboard/dist
```

Any OpenAI client works by pointing its base URL at the router:

```python
from openai import OpenAI
client = OpenAI(base_url="http://127.0.0.1:8080/v1", api_key="unused")
client.chat.completions.create(model="auto", messages=[{"role": "user", "content": "Explain RAII"}])
```

### Dashboard in development

```bash
cd dashboard
npm run dev          # proxies /api and /metrics to http://127.0.0.1:8080 (override with ROUTER_URL)
```

A dashboard hosted elsewhere can point at any router with `VITE_ROUTER_URL=http://host:8080`
at build time (the `/api/*` endpoints send `Access-Control-Allow-Origin: *`).

```bash
# how many requests the demo sends (default 60) and which telemetry it uses
REQUESTS=200 TELEMETRY=mock-stress scripts/demo.sh build
scripts\demo.ps1 -BuildDir build -Requests 200 -Telemetry mock-stress
```

## Configuration

```jsonc
{
  "listen": { "host": "127.0.0.1", "port": 8080 },
  "backends": [
    { "name": "light", "tier": "light", "url": "http://127.0.0.1:9001", "model": "light-model" },
    { "name": "heavy", "tier": "heavy", "url": "http://127.0.0.1:9002", "model": "heavy-model" }
  ],
  "routing": {
    "estimator": "heuristic",            // or "length"
    "complexity_threshold": 0.3,         // 0..1, scores at or above go to the heavy tier
    "gpu_pressure": { "enabled": true, "max_vram_ratio": 0.92, "max_temperature_c": 85 }
  },
  "telemetry": { "mode": "auto", "interval_ms": 1000 },   // auto | nvml | mock | mock-stress | none
  "upstream": { "connect_timeout_ms": 2000, "read_timeout_ms": 120000 },
  "dashboard_dir": ""
}
```

- Several backends may share a tier; each tier rotates round-robin over its replicas. A request
  pinned to an upstream model id rotates over the backends serving that model.
- Backend URLs are plain `http://host[:port]` (the build has no TLS, and the `/v1/...` paths are
  added by the router, so a base URL ending in `/v1` is rejected). Local servers rarely need TLS;
  a reverse proxy can terminate it in front of a remote one.
- Every value, including the command-line overrides, is validated at start-up; a bad estimator
  name, telemetry mode, threshold or URL stops the router with the offending field.
- `auto` telemetry uses NVML when the driver is present and falls back to the simulator
  (the dashboard labels it "simulated"). `nvml` fails fast if the driver is missing.
- Command-line flags override the file: `--host`, `--port`, `--telemetry`, `--dashboard`.
  `--quiet` only silences the per-request console log. Without `--config` the router uses the
  two demo backends above.

### The default heuristic

`HeuristicEstimator` is a weighted sum of five cheap features, each normalised to `[0, 1]`:

| Feature | Saturates at | Weight |
|---|---|---|
| Reasoning vocabulary (`explain`, `why`, `prove`, `design`, `refactor`, `step by step`, …) | 2 hits | 0.35 |
| Code (fenced block or many `;{}`) | present | 0.30 |
| Prompt length | 2000 chars | 0.20 |
| Conversation depth | 9 messages | 0.075 |
| Requested output (`max_tokens`) | 2048 | 0.075 |

It is deliberately simple and predictable. Weights and keywords are constructor parameters,
and a new estimator is one class plus one row in the estimator factory table.

## HTTP API

| Method | Path | Description |
|---|---|---|
| POST | `/v1/chat/completions` | OpenAI chat completions, buffered or streamed |
| POST | `/v1/completions` | legacy text completions |
| GET | `/v1/models` | `auto` plus one entry per backend |
| GET | `/api/metrics` | full snapshot as JSON |
| GET | `/api/events` | SSE stream, one `metrics` event per second (the dashboard falls back to polling `/api/metrics` and reconnects) |
| GET | `/api/backends` | configured backends |
| GET | `/metrics` | Prometheus text format |
| GET | `/healthz` | liveness |

Errors follow the OpenAI shape: `400 invalid_request_error` for malformed bodies and
`502 upstream_error` when a backend is unreachable. Bodies larger than 8 MiB or nested deeper
than 64 levels are refused before parsing, and new requests get `503` while the router stops. On streamed requests any upstream failure is
reported as a final SSE event carrying the same error object.

`ir_tokens_per_second` and the dashboard's speed mix two views on purpose: streamed requests report
decode speed, buffered ones report end-to-end speed (prefill included), because a buffered
response carries no timing for individual tokens.

### Prometheus metrics

| Metric | Type | Labels |
|---|---|---|
| `ir_requests_total`, `ir_request_errors_total`, `ir_completion_tokens_total` | counter | `backend`, `tier` |
| `ir_routes_total` | counter | `reason` (`pinned`, `gpu-pressure`, `complexity`, `fallback`) |
| `ir_request_latency_ms` | histogram | — |
| `ir_tokens_per_second`, `ir_latency_p95_ms` | gauge | — (recent window) |
| `ir_gpu_memory_used_bytes`, `ir_gpu_memory_total_bytes`, `ir_gpu_temperature_celsius`, `ir_gpu_utilization_percent`, `ir_gpu_power_watts` | gauge | `gpu`, `name`, `source` |

## Testing

- **C++ (GoogleTest, 123 tests)**: estimators, every policy and the chain order, the registry,
  the aggregator and both exporters, the NVML adapter against a fake driver table, the simulated
  GPUs, the sampler thread, SSE token metering across arbitrary chunk splits (bursts, reasoning
  and tool-call deltas, decode speed), configuration validation, the application service with an
  in-memory upstream (including failed streams), and end-to-end tests that run real HTTP between
  a client, the router and two fake upstreams (routing, streaming, pinning, 400s, 502s,
  Prometheus and the event stream).
- **NVML on hardware**: `NvmlLive.ReadsRealDeviceWhenAvailable` reads the real driver when
  present and is skipped otherwise, so CI stays green on runners without a GPU.
- **Dashboard (Vitest + Testing Library, 27 tests)**: scales and formatting, series shaping, the
  SSE source with its polling fallback (stream failed or silent), reconnection and aborts, and rendering of tiles, charts, tooltip
  and table.

## Project layout

```
apps/            router, fake upstream and load generator executables (composition roots)
                 and the small command-line library they share
config/          example configurations
dashboard/       React + Vite + TypeScript dashboard
include/ir/      public headers, one folder per module
src/             implementation (net/ holds the internal HTTP listener)
tests/           GoogleTest suites
scripts/         demo launchers
```

## Limitations and ideas

- The heuristic is lexical. A tiny classifier (or the light model itself grading the prompt)
  would fit behind the same `ComplexityEstimator` interface.
- Routing is per request; there is no queue-depth or latency-SLO policy yet — both would be one
  more link in the chain.
- Only NVIDIA GPUs are read. ROCm SMI or Apple's IOReport would be additional `GpuTelemetry`
  strategies.
- Every open stream (a completion or a dashboard tab) holds one of the 64 HTTP threads for as
  long as it lasts, and at most 256 further connections wait in the queue; an event-driven
  server would lift that limit.
- A streamed response commits its `200` before the upstream answers, so an upstream failure
  arrives as a final SSE error event rather than as an HTTP status. Waiting for the upstream
  headers first would fix it at the cost of a hand-off between threads.
- Stopping the router refuses new requests with `503`, lets buffered requests finish and ends
  open streams with a final error event at their next upstream chunk (recorded with status
  503). Either can take up to the upstream read timeout when a backend is silent.
- A client that disconnects mid-stream is recorded with status 499, as nginx does; it counts as
  a request but not as a backend error.
- No authentication: bind it to localhost or put it behind a reverse proxy.

## License

[MIT](LICENSE) © Mauro Simoes
