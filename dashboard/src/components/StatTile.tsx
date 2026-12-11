interface StatTileProps {
  label: string;
  value: string;
  detail?: string;
}

// Hero number for a single headline metric.
export function StatTile({ label, value, detail }: StatTileProps) {
  return (
    <div className="tile">
      <span className="tile-label">{label}</span>
      <span className="tile-value">{value}</span>
      {detail && <span className="tile-detail">{detail}</span>}
    </div>
  );
}
