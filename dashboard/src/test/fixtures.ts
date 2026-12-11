import type { MetricsSnapshot, RequestPoint } from "../api/types";

export function request(overrides: Partial<RequestPoint> = {}): RequestPoint {
  return {
    timestamp_ms: 1_700_000_000_000,
    backend: "light",
    tier: "light",
    complexity: 0.1,
    latency_ms: 120,
    ttft_ms: 30,
    tokens_per_second: 80,
    completion_tokens: 16,
    streamed: true,
    ok: true,
    ...overrides,
  };
}

export function snapshot(overrides: Partial<MetricsSnapshot> = {}): MetricsSnapshot {
  return {
    uptime_s: 75,
    requests_total: 3,
    errors_total: 0,
    completion_tokens_total: 48,
    latency_p50_ms: 120,
    latency_p95_ms: 900,
    ttft_p50_ms: 30,
    tokens_per_second_avg: 64.5,
    routes_by_tier: { light: 2, heavy: 1 },
    routes_by_reason: { complexity: 3 },
    backends: [],
    recent_requests: [
      request(),
      request({ timestamp_ms: 1_700_000_001_000, latency_ms: 140 }),
      request({ timestamp_ms: 1_700_000_002_000, backend: "heavy", tier: "heavy", latency_ms: 900 }),
    ],
    gpu_history: [
      {
        timestamp_ms: 1_700_000_000_000,
        source: "nvml",
        devices: [
          {
            index: 0,
            name: "Test GPU",
            memory_used_bytes: 4 * 2 ** 30,
            memory_total_bytes: 16 * 2 ** 30,
            temperature_c: 55,
            utilization_pct: 40,
            power_watts: 120,
          },
        ],
      },
    ],
    gpu_latest: null,
    ...overrides,
  };
}
