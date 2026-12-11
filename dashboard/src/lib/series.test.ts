import { request, snapshot } from "../test/fixtures";
import { gpuSeries, requestSeries, tierShares, tierSlot, vramPercent } from "./series";

describe("requestSeries", () => {
  it("splits requests per tier in a fixed order and skips failures", () => {
    const series = requestSeries(
      [request({ timestamp_ms: 2 }), request({ timestamp_ms: 1 }), request({ tier: "heavy", ok: false })],
      (r) => r.latency_ms,
    );
    expect(series.map((s) => s.id)).toEqual(["light", "heavy"]);
    expect(series[0].points.map((p) => p.x)).toEqual([1, 2]);
    expect(series[1].points).toHaveLength(0);
  });
});

describe("gpuSeries", () => {
  it("extracts one device over time", () => {
    const series = gpuSeries(snapshot().gpu_history, "vram", "VRAM", vramPercent);
    expect(series.points).toEqual([{ x: 1_700_000_000_000, y: 25 }]);
    expect(gpuSeries(snapshot().gpu_history, "x", "x", vramPercent, 3).points).toEqual([]);
  });
});

describe("tierShares", () => {
  it("computes shares and keeps both tiers", () => {
    expect(tierShares({ routes_by_tier: { heavy: 1, light: 3 } })).toEqual([
      { tier: "light", count: 3, share: 0.75 },
      { tier: "heavy", count: 1, share: 0.25 },
    ]);
    expect(tierShares({ routes_by_tier: {} }).every((s) => s.share === 0)).toBe(true);
  });

  it("gives each tier a stable colour slot", () => {
    expect(tierSlot("light")).toBe(1);
    expect(tierSlot("heavy")).toBe(2);
  });
});
