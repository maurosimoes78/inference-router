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
