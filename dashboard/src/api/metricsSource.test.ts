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
  const opened: FakeEventSource[] = [];
  const source = new ServerSentEventsSource({
    baseUrl: "http://router",
    pollIntervalMs: 10_000,
    reconnectMs: 5_000,
    createEventSource: (url) => {
      const created = new FakeEventSource(url);
      opened.push(created);
      return created as unknown as EventSource;
    },
    fetcher,
  });
  const states: ConnectionState[] = [];
  const onSnapshot = vi.fn();
  const unsubscribe = source.subscribe({ onSnapshot, onState: (s) => states.push(s) });
  return { events: opened[0], opened, states, onSnapshot, unsubscribe, fetcher };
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
    expect(fetcher).toHaveBeenCalledWith("http://router/api/metrics", expect.anything());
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

  it("reopens the event stream and stops polling once it is back", async () => {
    vi.useFakeTimers();
    try {
      const fetcher = vi.fn().mockResolvedValue({ ok: true, json: async () => snapshot() });
      const { events, opened, states, unsubscribe } = setup(fetcher);
      events.onerror?.();
      expect(opened).toHaveLength(1);
      await vi.advanceTimersByTimeAsync(5_000);
      expect(opened).toHaveLength(2);
      opened[1].emit("metrics", snapshot());
      expect(states[states.length - 1]).toBe("live");
      const calls = fetcher.mock.calls.length;
      await vi.advanceTimersByTimeAsync(4_000);
      expect(fetcher.mock.calls.length).toBe(calls);  // polling stopped
      unsubscribe();
    } finally {
      vi.useRealTimers();
    }
  });

  it("keeps a single poll in flight and aborts one that hangs", async () => {
    vi.useFakeTimers();
    try {
      const signals: AbortSignal[] = [];
      const fetcher = vi.fn((_url: string, init?: { signal?: AbortSignal }) => {
        signals.push(init!.signal!);
        return new Promise<Response>((_resolve, reject) =>
          init!.signal!.addEventListener("abort", () => reject(new Error("aborted"))),
        );
      });
      const { events, states, unsubscribe } = setup(fetcher);
      events.onerror?.();
      expect(states[states.length - 1]).toBe("offline");
      await vi.advanceTimersByTimeAsync(9_999);
      expect(fetcher).toHaveBeenCalledTimes(1);  // the hung poll blocks a second one
      await vi.advanceTimersByTimeAsync(1);
      expect(signals[0].aborted).toBe(true);
      await vi.advanceTimersByTimeAsync(10_000);
      expect(fetcher).toHaveBeenCalledTimes(2);
      unsubscribe();
    } finally {
      vi.useRealTimers();
    }
  });

  it("polls when the stream opens but stays silent", async () => {
    vi.useFakeTimers();
    try {
      const fetcher = vi.fn().mockResolvedValue({ ok: true, json: async () => snapshot() });
      const { states, unsubscribe } = setup(fetcher);
      await vi.advanceTimersByTimeAsync(5_000);
      expect(fetcher).toHaveBeenCalledTimes(1);
      expect(states[states.length - 1]).toBe("polling");
      unsubscribe();
    } finally {
      vi.useRealTimers();
    }
  });

  it("treats a stream that stalls after its first event as failed", async () => {
    vi.useFakeTimers();
    try {
      const fetcher = vi.fn().mockResolvedValue({ ok: true, json: async () => snapshot() });
      const { events, states, unsubscribe } = setup(fetcher);
      events.emit("metrics", snapshot());
      await vi.advanceTimersByTimeAsync(4_000);
      events.emit("metrics", snapshot());  // still alive: the watchdog restarts
      await vi.advanceTimersByTimeAsync(4_000);
      expect(fetcher).not.toHaveBeenCalled();
      await vi.advanceTimersByTimeAsync(1_000);  // 5 s of silence
      expect(events.closed).toBe(true);
      expect(fetcher).toHaveBeenCalledTimes(1);
      expect(states[states.length - 1]).toBe("polling");
      unsubscribe();
    } finally {
      vi.useRealTimers();
    }
  });

  it("does not flash offline when a reconnect fails while polling works", async () => {
    vi.useFakeTimers();
    try {
      const fetcher = vi.fn().mockResolvedValue({ ok: true, json: async () => snapshot() });
      const { events, opened, states, unsubscribe } = setup(fetcher);
      events.onerror?.();
      await vi.advanceTimersByTimeAsync(5_000);  // reconnect attempt
      const before = states.length;
      opened[1].onerror?.();
      expect(states.slice(before)).not.toContain("offline");
      unsubscribe();
    } finally {
      vi.useRealTimers();
    }
  });

  it("reports offline when a live stream fails after an earlier successful poll", async () => {
    vi.useFakeTimers();
    try {
      const fetcher = vi.fn().mockResolvedValue({ ok: true, json: async () => snapshot() });
      const { events, opened, states, unsubscribe } = setup(fetcher);
      events.onerror?.();
      await vi.advanceTimersByTimeAsync(5_000);  // a poll succeeded, then the stream reopens
      opened[1].emit("metrics", snapshot());
      opened[1].onerror?.();
      expect(states[states.length - 1]).toBe("offline");
      unsubscribe();
    } finally {
      vi.useRealTimers();
    }
  });

  it("aborts the poll in flight on unsubscribe", async () => {
    let signal: AbortSignal | undefined;
    const fetcher = vi.fn((_url: string, init?: { signal?: AbortSignal }) => {
      signal = init!.signal;
      return new Promise<Response>(() => {});
    });
    const { events, unsubscribe } = setup(fetcher);
    events.onerror?.();
    unsubscribe();
    expect(signal?.aborted).toBe(true);
  });

  it("stops delivering after unsubscribe", () => {
    const { events, onSnapshot, unsubscribe } = setup();
    unsubscribe();
    events.emit("metrics", snapshot());
    expect(onSnapshot).not.toHaveBeenCalled();
    expect(events.closed).toBe(true);
  });
});
