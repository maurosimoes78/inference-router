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
  createEventSource?: EventSourceFactory;
  fetcher?: Fetcher;
}

// Adapter over the router's SSE endpoint. While the event stream is down it
// reports "offline", polls /api/metrics (one request in flight at a time, a
// poll slower than the interval is aborted) and keeps trying to reopen the
// stream; the first pushed event stops the polling again.
export class ServerSentEventsSource implements MetricsSource {
  private readonly baseUrl: string;
  private readonly pollIntervalMs: number;
  private readonly reconnectMs: number;
  private readonly createEventSource: EventSourceFactory;
  private readonly fetcher: Fetcher;

  constructor(options: ServerSentEventsOptions = {}) {
    this.baseUrl = options.baseUrl ?? "";
    this.pollIntervalMs = options.pollIntervalMs ?? 2000;
    this.reconnectMs = options.reconnectMs ?? 10_000;
    this.createEventSource = options.createEventSource ?? ((url) => new EventSource(url));
    this.fetcher = options.fetcher ?? ((url, init) => fetch(url, init));
  }

  subscribe(listener: MetricsListener): () => void {
    let closed = false;
    let events: EventSource | undefined;
    let pollTimer: ReturnType<typeof setInterval> | undefined;
    let reconnectTimer: ReturnType<typeof setTimeout> | undefined;
    let polling = false;

    const poll = async () => {
      if (polling) return;
      polling = true;
      const abort = new AbortController();
      const deadline = setTimeout(() => abort.abort(), this.pollIntervalMs);
      try {
        const response = await this.fetcher(`${this.baseUrl}/api/metrics`, { signal: abort.signal });
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        const snapshot = (await response.json()) as MetricsSnapshot;
        if (!closed && pollTimer) {
          listener.onSnapshot(snapshot);
          listener.onState("polling");
        }
      } catch {
        if (!closed && pollTimer) listener.onState("offline");
      } finally {
        clearTimeout(deadline);
        polling = false;
      }
    };

    const stopPolling = () => {
      if (pollTimer) clearInterval(pollTimer);
      pollTimer = undefined;
    };

    const connect = () => {
      reconnectTimer = undefined;
      events = this.createEventSource(`${this.baseUrl}/api/events`);
      events.addEventListener("metrics", (event) => {
        if (closed) return;
        stopPolling();
        listener.onSnapshot(JSON.parse((event as MessageEvent<string>).data) as MetricsSnapshot);
        listener.onState("live");
      });
      events.onerror = () => {
        if (closed) return;
        events?.close();
        listener.onState("offline");
        if (!pollTimer) {
          pollTimer = setInterval(() => void poll(), this.pollIntervalMs);
          void poll();
        }
        if (!reconnectTimer) reconnectTimer = setTimeout(connect, this.reconnectMs);
      };
    };

    listener.onState("connecting");
    connect();

    return () => {
      closed = true;
      events?.close();
      stopPolling();
      if (reconnectTimer) clearTimeout(reconnectTimer);
    };
  }
}
