import type { RequestPoint } from "../api/types";
import { PLACEHOLDER, formatClock, formatMs, formatRate } from "../lib/format";

interface RequestTableProps {
  requests: RequestPoint[];
  limit?: number;
}

// Table view of the most recent requests (the accessible twin of the charts).
export function RequestTable({ requests, limit = 12 }: RequestTableProps) {
  const rows = [...requests].reverse().slice(0, limit);
  return (
    <table className="requests">
      <caption>Recent requests</caption>
      <thead>
        <tr>
          <th scope="col">Time</th>
          <th scope="col">Backend</th>
          <th scope="col">Tier</th>
          <th scope="col">Complexity</th>
          <th scope="col">Latency</th>
          <th scope="col">TTFT</th>
          <th scope="col">Speed</th>
          <th scope="col">Tokens</th>
          <th scope="col">Status</th>
        </tr>
      </thead>
      <tbody>
        {rows.length === 0 && (
          <tr>
            <td colSpan={9}>No requests yet.</td>
          </tr>
        )}
        {rows.map((r, i) => (
          <tr key={`${r.timestamp_ms}-${i}`}>
            <td>{formatClock(r.timestamp_ms)}</td>
            <td>{r.backend}</td>
            <td>{r.tier}</td>
            <td>{r.complexity.toFixed(2)}</td>
            <td>{formatMs(r.latency_ms)}</td>
            <td>{r.streamed && r.ttft_ms > 0 ? formatMs(r.ttft_ms) : PLACEHOLDER}</td>
            <td>{formatRate(r.tokens_per_second)}</td>
            <td>{r.completion_tokens}</td>
            <td>{r.ok ? "ok" : "error"}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}
