// Wire format of GET /api/metrics and of each `metrics` event on /api/events.

export type Tier = "light" | "heavy";

export interface GpuDevice {
  index: number;
  name: string;
  memory_used_bytes: number;
  memory_total_bytes: number;
  temperature_c: number;
  utilization_pct: number;
  power_watts: number;
}

export interface GpuSample {
  timestamp_ms: number;
  source: "nvml" | "mock" | "none" | string;
  devices: GpuDevice[];
}

export interface RequestPoint {
  timestamp_ms: number;
  backend: string;
  tier: Tier;
  complexity: number;
  latency_ms: number;
  ttft_ms: number;
  tokens_per_second: number;
  completion_tokens: number;
  streamed: boolean;
  ok: boolean;
}

export interface BackendStats {
  name: string;
  tier: Tier;
  requests: number;
  errors: number;
  completion_tokens: number;
  latency_ms_avg: number;
}

export interface MetricsSnapshot {
  uptime_s: number;
  requests_total: number;
  errors_total: number;
  completion_tokens_total: number;
  latency_p50_ms: number;
  latency_p95_ms: number;
  ttft_p50_ms: number;
  tokens_per_second_avg: number;
  routes_by_tier: Partial<Record<Tier, number>>;
  routes_by_reason: Record<string, number>;
  backends: BackendStats[];
  recent_requests: RequestPoint[];
  gpu_history: GpuSample[];
  gpu_latest: GpuSample | null;
}
