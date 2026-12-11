import type { MetricsSnapshot } from "./types";

export type ConnectionState = "connecting" | "live" | "polling" | "offline";

export interface MetricsListener {
  onSnapshot(snapshot: MetricsSnapshot): void;
  onState(state: ConnectionState): void;
}

// Port for anything that delivers snapshots (Observer subject). The UI only
// depends on this interface; the concrete transport is chosen in main.tsx.
export interface MetricsSource {
  subscribe(listener: MetricsListener): () => void;
}

type EventSourceFactory = (url: string) => EventSource;
type Fetcher = (url: string, init?: { signal?: AbortSignal }) => Promise<Response>;

interface ServerSentEventsOptions {
  baseUrl?: string;
  pollIntervalMs?: number;
  reconnectMs?: number;
  stallTimeoutMs?: number;
  createEventSource?: EventSourceFactory;
  fetcher?: Fetcher;
}

// Adapter over the router's SSE endpoint. A stream that errors, or stays
// silent longer than stallTimeoutMs (before or after its first event: a
// buffering proxy, a frozen router, a dropped connection), is closed; the
// source then polls /api/metrics (one request in flight, a poll slower than
// the interval is aborted) and reopens the stream after reconnectMs. The
// first pushed event stops the polling.
export class ServerSentEventsSource implements MetricsSource {
  private readonly baseUrl: string;
  private readonly pollIntervalMs: number;
  private readonly reconnectMs: number;
  private readonly stallTimeoutMs: number;
  private readonly createEventSource: EventSourceFactory;
  private readonly fetcher: Fetcher;

  constructor(options: ServerSentEventsOptions = {}) {
    this.baseUrl = options.baseUrl ?? "";
    this.pollIntervalMs = options.pollIntervalMs ?? 2000;
    this.reconnectMs = options.reconnectMs ?? 10_000;
    this.stallTimeoutMs = options.stallTimeoutMs ?? 5_000;
    this.createEventSource = options.createEventSource ?? ((url) => new EventSource(url));
    this.fetcher = options.fetcher ?? ((url, init) => fetch(url, init));
  }

  subscribe(listener: MetricsListener): () => void {
    const { baseUrl, createEventSource } = this;
    let closed = false;
    let events: EventSource | undefined;
    let pollTimer: ReturnType<typeof setInterval> | undefined;
    let reconnectTimer: ReturnType<typeof setTimeout> | undefined;
    let polling: AbortController | undefined;
    let lastPollOk = false;
    let watchdog: ReturnType<typeof setTimeout> | undefined;

    const poll = async () => {
      if (polling) return;
      const abort = new AbortController();
      polling = abort;
      const deadline = setTimeout(() => abort.abort(), this.pollIntervalMs);
      try {
        const response = await this.fetcher(`${this.baseUrl}/api/metrics`, { signal: abort.signal });
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        const snapshot = (await response.json()) as MetricsSnapshot;
        if (!closed && pollTimer) {
          lastPollOk = true;
          listener.onSnapshot(snapshot);
          listener.onState("polling");
        }
      } catch {
        if (!closed && pollTimer) {
          lastPollOk = false;
          listener.onState("offline");
        }
      } finally {
        clearTimeout(deadline);
        polling = undefined;
      }
    };

    const startPolling = () => {
      if (pollTimer) return;
      pollTimer = setInterval(() => void poll(), this.pollIntervalMs);
      void poll();
    };

    const stopPolling = () => {
      if (pollTimer) clearInterval(pollTimer);
      pollTimer = undefined;
      polling?.abort();
      lastPollOk = false;  // a later failure must be reported, not masked
    };

    const fail = () => {
      if (closed) return;
      clearTimeout(watchdog);
      watchdog = undefined;
      events?.close();
      if (!lastPollOk) listener.onState("offline");
      startPolling();
      if (!reconnectTimer) reconnectTimer = setTimeout(connect, this.reconnectMs);
    };

    const armWatchdog = () => {
      clearTimeout(watchdog);
      watchdog = setTimeout(fail, this.stallTimeoutMs);
    };

    function connect() {
      reconnectTimer = undefined;
      events = createEventSource(`${baseUrl}/api/events`);
      armWatchdog();
      events.addEventListener("metrics", (event) => {
        if (closed) return;
        armWatchdog();
        stopPolling();
        listener.onSnapshot(JSON.parse((event as MessageEvent<string>).data) as MetricsSnapshot);
        listener.onState("live");
      });
      events.onerror = fail;
    }

    listener.onState("connecting");
    connect();

    return () => {
      closed = true;
      events?.close();
      stopPolling();
      clearTimeout(reconnectTimer);
      clearTimeout(watchdog);
    };
  }
}
