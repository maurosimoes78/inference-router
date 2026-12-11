// Colour key of a categorical slot, shared by legends and tooltips.
export function Swatch({ slot }: { slot: number }) {
  return <span className="swatch" style={{ background: `var(--series-${slot})` }} />;
}
