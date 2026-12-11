import { act, cleanup, fireEvent, render, screen } from "@testing-library/react";
import { App } from "./App";
import type { MetricsListener, MetricsSource } from "./api/metricsSource";
import { snapshot } from "./test/fixtures";

class ManualSource implements MetricsSource {
  listener: MetricsListener | null = null;
  subscribe(listener: MetricsListener) {
    this.listener = listener;
    return () => {
      this.listener = null;
    };
  }
}

afterEach(cleanup);

describe("App", () => {
  it("shows a waiting state before the first snapshot", () => {
    render(<App source={new ManualSource()} />);
    expect(screen.getByText("Waiting for the router…")).toBeTruthy();
  });

  it("renders tiles, charts and the request table from a snapshot", () => {
    const source = new ManualSource();
    render(<App source={source} />);
    const latest = snapshot().gpu_history[0];
    act(() => {
      source.listener!.onSnapshot(snapshot({ gpu_latest: latest }));
      source.listener!.onState("live");
    });

    expect(screen.getByText("Live")).toBeTruthy();
    expect(screen.getByText("GPU: nvml")).toBeTruthy();
    expect(screen.getByText("25%")).toBeTruthy();
    expect(screen.getByText("4.0 GiB of 16 GiB")).toBeTruthy();
    expect(screen.getByRole("img", { name: "Latency per request" })).toBeTruthy();
    expect(screen.getByRole("img", { name: "GPU power draw (W)" })).toBeTruthy();
    expect(screen.getByLabelText("Latency per request legend").textContent).toContain("Heavy model");
    expect(screen.getAllByRole("row")).toHaveLength(4);
  });

  it("labels simulated telemetry and the absence of a GPU", () => {
    const source = new ManualSource();
    render(<App source={source} />);
    act(() =>
      source.listener!.onSnapshot(
        snapshot({ gpu_history: [], gpu_latest: { timestamp_ms: 0, source: "mock", devices: [] } }),
      ),
    );
    expect(screen.getByText("GPU: simulated")).toBeTruthy();
    expect(screen.getByText("No GPU telemetry", { selector: ".tile-detail" })).toBeTruthy();
  });

  it("shows a tooltip when hovering a chart", () => {
    const source = new ManualSource();
    render(<App source={source} />);
    act(() => source.listener!.onSnapshot(snapshot()));
    const chart = screen.getByRole("img", { name: "Latency per request" });
    chart.getBoundingClientRect = () => ({ left: 0, width: 640, top: 0, height: 220 }) as DOMRect;
    fireEvent.mouseMove(chart.querySelector(".hit-area")!, { clientX: 300 });
    const tooltip = document.querySelector(".tooltip");
    expect(tooltip?.textContent).toContain("Light model");
    expect(tooltip?.textContent).toContain("Heavy model");
  });
});
