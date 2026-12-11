import type { MetricsSource } from "./api/metricsSource";
import type { GpuDevice, MetricsSnapshot } from "./api/types";
import { LineChart } from "./components/LineChart";
import { RequestTable } from "./components/RequestTable";
import { RouteSplit } from "./components/RouteSplit";
import { StatTile } from "./components/StatTile";
import { useMetrics } from "./hooks/useMetrics";
import { PLACEHOLDER, formatBytes, formatDuration, formatMs, formatPercent, formatRate, formatWatts } from "./lib/format";
import { gpuSeries, primaryDevice, requestSeries, tierShares, vramPercent } from "./lib/series";

const NO_GPU = "No GPU telemetry";
const percentOf100 = (value: number) => formatPercent(value / 100);

interface GpuChart {
  id: string;
  title: string;
  label: string;
  value: (device: GpuDevice) => number;
  format: (value: number) => string;
  yMax?: number;
}

// One single-series chart per hardware reading (never two units on one axis).
const GPU_CHARTS: GpuChart[] = [
  { id: "vram", title: "VRAM in use (%)", label: "VRAM", value: vramPercent, format: percentOf100, yMax: 100 },
  { id: "temperature", title: "GPU temperature (°C)", label: "Temperature", value: (d) => d.temperature_c, format: (v) => `${Math.round(v)}` },
  { id: "utilization", title: "GPU utilisation (%)", label: "Utilisation", value: (d) => d.utilization_pct, format: percentOf100, yMax: 100 },
  { id: "power", title: "GPU power draw (W)", label: "Power", value: (d) => d.power_watts, format: formatWatts },
];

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
              value={percentOf100(vramPercent(device))}
              detail={`${formatBytes(device.memory_used_bytes)} of ${formatBytes(device.memory_total_bytes)}`}
            />
            <StatTile label="GPU" value={`${device.temperature_c} °C`} detail={`${device.utilization_pct}% busy · ${formatWatts(device.power_watts)} · ${device.name}`} />
          </>
        ) : (
          <StatTile label="GPU" value={PLACEHOLDER} detail={NO_GPU} />
        )}
      </section>

      <section className="grid-2">
        <LineChart title="Latency per request" series={requestSeries(requests, (r) => r.latency_ms)} formatValue={formatMs} />
        <LineChart title="Tokens per second" series={requestSeries(requests, (r) => r.tokens_per_second)} formatValue={(v) => v.toFixed(0)} />
        {GPU_CHARTS.map((chart) => (
          <LineChart
            key={chart.id}
            title={chart.title}
            series={[gpuSeries(history, chart.id, chart.label, chart.value)]}
            formatValue={chart.format}
            yMax={chart.yMax}
            emptyText={NO_GPU}
          />
        ))}
        <RouteSplit shares={tierShares(snapshot)} reasons={snapshot.routes_by_reason} />
      </section>

      <RequestTable requests={requests} />
    </>
  );
}
