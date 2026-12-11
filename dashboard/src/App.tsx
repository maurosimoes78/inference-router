import type { MetricsSource } from "./api/metricsSource";
import type { MetricsSnapshot } from "./api/types";
import { LineChart } from "./components/LineChart";
import { RequestTable } from "./components/RequestTable";
import { RouteSplit } from "./components/RouteSplit";
import { StatTile } from "./components/StatTile";
import { useMetrics } from "./hooks/useMetrics";
import { formatBytes, formatDuration, formatMs, formatPercent, formatRate } from "./lib/format";
import { gpuSeries, primaryDevice, requestSeries, tierShares, vramPercent } from "./lib/series";

const STATE_LABEL = {
  connecting: "Connecting…",
  live: "Live",
  polling: "Polling",
  offline: "Router offline",
} as const;

export function App({ source }: { source: MetricsSource }) {
  const { snapshot, state } = useMetrics(source);

  return (
    <main className="viz-root">
      <header className="top">
        <h1>Inference Router</h1>
        <span className={`status status-${state}`} role="status">
          {STATE_LABEL[state]}
        </span>
        {snapshot?.gpu_latest && (
          <span className="badge" title="Telemetry source">
            GPU: {snapshot.gpu_latest.source === "mock" ? "simulated" : snapshot.gpu_latest.source}
          </span>
        )}
      </header>
      {snapshot ? <Dashboard snapshot={snapshot} /> : <p className="chart-empty">Waiting for the router…</p>}
    </main>
  );
}

function Dashboard({ snapshot }: { snapshot: MetricsSnapshot }) {
  const device = primaryDevice(snapshot);
  const requests = snapshot.recent_requests;
  const history = snapshot.gpu_history;

  return (
    <>
      <section className="tiles" aria-label="Key figures">
        <StatTile label="Requests" value={String(snapshot.requests_total)} detail={`${snapshot.errors_total} errors · up ${formatDuration(snapshot.uptime_s)}`} />
        <StatTile label="Latency p50 / p95" value={formatMs(snapshot.latency_p50_ms)} detail={`p95 ${formatMs(snapshot.latency_p95_ms)}`} />
        <StatTile label="Time to first token" value={formatMs(snapshot.ttft_p50_ms)} detail="p50, streamed requests" />
        <StatTile label="Generation speed" value={formatRate(snapshot.tokens_per_second_avg)} detail={`${snapshot.completion_tokens_total} tokens total`} />
        {device ? (
          <>
            <StatTile
              label="VRAM"
              value={formatPercent(vramPercent(device) / 100)}
              detail={`${formatBytes(device.memory_used_bytes)} of ${formatBytes(device.memory_total_bytes)}`}
            />
            <StatTile label="GPU" value={`${device.temperature_c} °C`} detail={`${device.utilization_pct}% busy · ${Math.round(device.power_watts)} W · ${device.name}`} />
          </>
        ) : (
          <StatTile label="GPU" value="–" detail="No GPU telemetry" />
        )}
      </section>

      <section className="grid-2">
        <LineChart title="Latency per request" series={requestSeries(requests, (r) => r.latency_ms)} formatValue={formatMs} />
        <LineChart title="Tokens per second" series={requestSeries(requests, (r) => r.tokens_per_second)} formatValue={(v) => v.toFixed(0)} />
        <LineChart
          title="VRAM in use (%)"
          series={[gpuSeries(history, "vram", "VRAM", vramPercent)]}
          formatValue={(v) => `${Math.round(v)}%`}
          yMax={100}
          emptyText="No GPU telemetry"
        />
        <LineChart
          title="GPU temperature (°C)"
          series={[gpuSeries(history, "temperature", "Temperature", (d) => d.temperature_c)]}
          formatValue={(v) => `${Math.round(v)}`}
          emptyText="No GPU telemetry"
        />
        <LineChart
          title="GPU utilisation (%)"
          series={[gpuSeries(history, "utilization", "Utilisation", (d) => d.utilization_pct)]}
          formatValue={(v) => `${Math.round(v)}%`}
          yMax={100}
          emptyText="No GPU telemetry"
        />
        <RouteSplit shares={tierShares(snapshot)} reasons={snapshot.routes_by_reason} />
      </section>

      <RequestTable requests={requests} />
    </>
  );
}
