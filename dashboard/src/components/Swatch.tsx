// CSS colour of categorical slot `slot` (1-based), defined in styles.css.
export const seriesColor = (slot: number) => `var(--series-${slot})`;

// Colour key of a categorical slot, shared by legends and tooltips.
export function Swatch({ slot }: { slot: number }) {
  return <span className="swatch" style={{ background: seriesColor(slot) }} />;
}
