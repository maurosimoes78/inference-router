import type { GpuDevice, GpuSample, MetricsSnapshot, RequestPoint, Tier } from "../api/types";

export interface Point {
  x: number;
  y: number;
}

export interface Series {
  id: string;
  label: string;
  points: Point[];
}

const TIERS: Tier[] = ["light", "heavy"];

// Categorical colour slot of a tier; fixed so a tier keeps its colour even
// when the other one has no data.
export const tierSlot = (tier: Tier): number => TIERS.indexOf(tier) + 1;

// One series per tier, in a fixed order so colours follow the tier, not rank.
export function requestSeries(
  requests: RequestPoint[],
  value: (request: RequestPoint) => number,
): Series[] {
  return TIERS.map((tier) => ({
    id: tier,
    label: tier === "light" ? "Light model" : "Heavy model",
    points: requests
      .filter((r) => r.tier === tier && r.ok)
      .map((r) => ({ x: r.timestamp_ms, y: value(r) }))
      .sort((a, b) => a.x - b.x),
  }));
}

export function gpuSeries(
  history: GpuSample[],
  id: string,
  label: string,
  value: (device: GpuDevice) => number,
  deviceIndex = 0,
): Series {
  const points = history.flatMap((sample) => {
    const device = sample.devices.find((d) => d.index === deviceIndex);
    return device ? [{ x: sample.timestamp_ms, y: value(device) }] : [];
  });
  return { id, label, points };
}

export const vramPercent = (d: GpuDevice) =>
  d.memory_total_bytes > 0 ? (100 * d.memory_used_bytes) / d.memory_total_bytes : 0;

export interface TierShare {
  tier: Tier;
  count: number;
  share: number;
}

export function tierShares(snapshot: Pick<MetricsSnapshot, "routes_by_tier">): TierShare[] {
  const counts = TIERS.map((tier) => snapshot.routes_by_tier[tier] ?? 0);
  const total = counts.reduce((a, b) => a + b, 0);
  return TIERS.map((tier, i) => ({ tier, count: counts[i], share: total ? counts[i] / total : 0 }));
}

export function primaryDevice(snapshot: MetricsSnapshot): GpuDevice | undefined {
  return snapshot.gpu_latest?.devices[0];
}
