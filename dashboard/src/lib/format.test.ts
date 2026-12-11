import { formatBytes, formatDuration, formatMs, formatPercent, formatRate, formatWatts } from "./format";

describe("format", () => {
  it("formats bytes with binary units", () => {
    expect(formatBytes(0)).toBe("0 B");
    expect(formatBytes(512)).toBe("512 B");
    expect(formatBytes(1536)).toBe("1.5 KiB");
    expect(formatBytes(16 * 2 ** 30)).toBe("16 GiB");
  });

  it("formats durations", () => {
    expect(formatMs(12.4)).toBe("12 ms");
    expect(formatMs(2500)).toBe("2.50 s");
    expect(formatMs(Number.NaN)).toBe("–");
    expect(formatDuration(42)).toBe("42s");
    expect(formatDuration(125)).toBe("2m 5s");
    expect(formatDuration(3720)).toBe("1h 2m");
  });

  it("formats rates and ratios", () => {
    expect(formatRate(64.25)).toBe("64.3 tok/s");
    expect(formatRate(250.4)).toBe("250 tok/s");
    expect(formatPercent(0.926)).toBe("93%");
    expect(formatWatts(123.6)).toBe("124 W");
  });
});
