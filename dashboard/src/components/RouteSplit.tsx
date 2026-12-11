import { formatPercent } from "../lib/format";
import { tierSlot, type TierShare } from "../lib/series";

interface RouteSplitProps {
  shares: TierShare[];
  reasons: Record<string, number>;
}

// Part-to-whole of routing decisions: one stacked bar plus labelled counts.
export function RouteSplit({ shares, reasons }: RouteSplitProps) {
  const total = shares.reduce((sum, s) => sum + s.count, 0);
  return (
    <figure className="chart">
      <figcaption>Routing decisions</figcaption>
      <div className="split-bar" role="img" aria-label="Share of requests per tier">
        {total === 0 ? (
          <div className="split-empty" />
        ) : (
          shares
            .filter((s) => s.count > 0)
            .map((s) => (
              <div
                key={s.tier}
                className="split-segment"
                style={{ flexGrow: s.count, background: `var(--series-${tierSlot(s.tier)})` }}
                title={`${s.tier}: ${s.count}`}
              />
            ))
        )}
      </div>
      <ul className="legend">
        {shares.map((s) => (
          <li key={s.tier}>
            <span className="swatch" style={{ background: `var(--series-${tierSlot(s.tier)})` }} />
            {s.tier} · {s.count} ({formatPercent(s.share)})
          </li>
        ))}
      </ul>
      <dl className="reasons">
        {Object.entries(reasons).map(([reason, count]) => (
          <div key={reason}>
            <dt>{reason}</dt>
            <dd>{count}</dd>
          </div>
        ))}
      </dl>
    </figure>
  );
}
