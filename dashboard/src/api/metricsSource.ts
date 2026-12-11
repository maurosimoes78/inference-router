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
type Fetcher = (url: string) => Promise<Response>;

interface ServerSentEventsOptions {
  baseUrl?: string;
  pollIntervalMs?: number;
  createEventSource?: EventSourceFactory;
  fetcher?: Fetcher;
}

// Adapter over the router's SSE endpoint. Falls back to polling /api/metrics
// when the event stream cannot be opened (e.g. behind a buffering proxy).
export class ServerSentEventsSource implements MetricsSource {
  private readonly baseUrl: string;
  private readonly pollIntervalMs: number;
  private readonly createEventSource: EventSourceFactory;
  private readonly fetcher: Fetcher;

  constructor(options: ServerSentEventsOptions = {}) {
    this.baseUrl = options.baseUrl ?? "";
    this.pollIntervalMs = options.pollIntervalMs ?? 2000;
    this.createEventSource = options.createEventSource ?? ((url) => new EventSource(url));
    this.fetcher = options.fetcher ?? ((url) => fetch(url));
  }

  subscribe(listener: MetricsListener): () => void {
    let closed = false;
    let timer: ReturnType<typeof setInterval> | undefined;
    listener.onState("connecting");

    const poll = async () => {
      try {
        const response = await this.fetcher(`${this.baseUrl}/api/metrics`);
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        const snapshot = (await response.json()) as MetricsSnapshot;
        if (!closed) {
          listener.onSnapshot(snapshot);
          listener.onState("polling");
        }
      } catch {
        if (!closed) listener.onState("offline");
      }
    };

    const events = this.createEventSource(`${this.baseUrl}/api/events`);
    events.addEventListener("metrics", (event) => {
      if (closed) return;
      listener.onSnapshot(JSON.parse((event as MessageEvent<string>).data) as MetricsSnapshot);
      listener.onState("live");
    });
    events.onerror = () => {
      if (closed || timer) return;
      events.close();
      void poll();
      timer = setInterval(() => void poll(), this.pollIntervalMs);
    };

    return () => {
      closed = true;
      events.close();
      if (timer) clearInterval(timer);
    };
  }
}
