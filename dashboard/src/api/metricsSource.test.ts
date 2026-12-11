import { snapshot } from "../test/fixtures";
import { ServerSentEventsSource, type ConnectionState } from "./metricsSource";

class FakeEventSource {
  listeners: Record<string, (event: MessageEvent<string>) => void> = {};
  onerror: (() => void) | null = null;
  closed = false;
  constructor(public url: string) {}
  addEventListener(type: string, listener: (event: MessageEvent<string>) => void) {
    this.listeners[type] = listener;
  }
  emit(type: string, data: unknown) {
    this.listeners[type]?.({ data: JSON.stringify(data) } as MessageEvent<string>);
  }
  close() {
    this.closed = true;
  }
}

function setup(fetcher = vi.fn()) {
  let events!: FakeEventSource;
  const source = new ServerSentEventsSource({
    baseUrl: "http://router",
    pollIntervalMs: 10_000,
    createEventSource: (url) => (events = new FakeEventSource(url)) as unknown as EventSource,
    fetcher,
  });
  const states: ConnectionState[] = [];
  const onSnapshot = vi.fn();
  const unsubscribe = source.subscribe({ onSnapshot, onState: (s) => states.push(s) });
  return { events, states, onSnapshot, unsubscribe, fetcher };
}

describe("ServerSentEventsSource", () => {
  it("delivers pushed snapshots", () => {
    const { events, states, onSnapshot } = setup();
    expect(events.url).toBe("http://router/api/events");
    events.emit("metrics", snapshot());
    expect(onSnapshot).toHaveBeenCalledWith(expect.objectContaining({ requests_total: 3 }));
    expect(states).toEqual(["connecting", "live"]);
  });

  it("falls back to polling when the stream fails", async () => {
    const fetcher = vi.fn().mockResolvedValue({ ok: true, json: async () => snapshot() });
    const { events, states, onSnapshot, unsubscribe } = setup(fetcher);
    events.onerror?.();
    await vi.waitFor(() => expect(onSnapshot).toHaveBeenCalled());
    expect(events.closed).toBe(true);
    expect(fetcher).toHaveBeenCalledWith("http://router/api/metrics");
    expect(states).toContain("polling");
    unsubscribe();
  });

  it("reports offline when polling fails", async () => {
    const fetcher = vi.fn().mockRejectedValue(new Error("down"));
    const { events, states, unsubscribe } = setup(fetcher);
    events.onerror?.();
    await vi.waitFor(() => expect(states).toContain("offline"));
    unsubscribe();
  });

  it("stops delivering after unsubscribe", () => {
    const { events, onSnapshot, unsubscribe } = setup();
    unsubscribe();
    events.emit("metrics", snapshot());
    expect(onSnapshot).not.toHaveBeenCalled();
    expect(events.closed).toBe(true);
  });
});
