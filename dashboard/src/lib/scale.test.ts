import { linearScale, nearestIndex, niceTicks } from "./scale";

describe("linearScale", () => {
  it("maps domain to range", () => {
    const s = linearScale([0, 10], [100, 200]);
    expect(s(0)).toBe(100);
    expect(s(5)).toBe(150);
    expect(s(10)).toBe(200);
  });

  it("centres a degenerate domain", () => {
    expect(linearScale([3, 3], [0, 100])(3)).toBe(50);
  });
});

describe("niceTicks", () => {
  it("uses round steps that cover the maximum", () => {
    expect(niceTicks(87)).toEqual([0, 50, 100]);
    expect(niceTicks(100, 5)).toEqual([0, 20, 40, 60, 80, 100]);
    expect(niceTicks(0.37)).toEqual([0, 0.1, 0.2, 0.3, 0.4]);
  });

  it("handles empty data", () => {
    expect(niceTicks(0)).toEqual([0, 1]);
    expect(niceTicks(5e-324)).toEqual([0, 5e-324]);
  });
});

describe("nearestIndex", () => {
  it("finds the closest x", () => {
    const xs = [0, 10, 20, 30];
    expect(nearestIndex(xs, -5)).toBe(0);
    expect(nearestIndex(xs, 14)).toBe(1);
    expect(nearestIndex(xs, 16)).toBe(2);
    expect(nearestIndex(xs, 99)).toBe(3);
    expect(nearestIndex([], 1)).toBe(-1);
  });
});
