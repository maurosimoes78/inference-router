import { Swatch } from "./Swatch";

export interface LegendItem {
  key: string;
  slot: number;
  label: string;
}

// Colour key shared by every chart that shows two or more series.
export function Legend({ items, label }: { items: LegendItem[]; label?: string }) {
  return (
    <ul className="legend" aria-label={label}>
      {items.map((item) => (
        <li key={item.key}>
          <Swatch slot={item.slot} />
          {item.label}
        </li>
      ))}
    </ul>
  );
}
