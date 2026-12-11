import { useEffect, useState } from "react";
import type { ConnectionState, MetricsSource } from "../api/metricsSource";
import type { MetricsSnapshot } from "../api/types";

export function useMetrics(source: MetricsSource) {
  const [snapshot, setSnapshot] = useState<MetricsSnapshot | null>(null);
  const [state, setState] = useState<ConnectionState>("connecting");

  useEffect(
    () => source.subscribe({ onSnapshot: setSnapshot, onState: setState }),
    [source],
  );

  return { snapshot, state };
}
