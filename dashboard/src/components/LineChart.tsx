import { useState, type MouseEvent } from "react";
import { formatClock } from "../lib/format";
import { linearScale, nearestIndex, niceTicks } from "../lib/scale";
import type { Series } from "../lib/series";

interface LineChartProps {
  title: string;
  series: Series[];
  formatValue: (value: number) => string;
  yMax?: number;
  emptyText?: string;
}

const WIDTH = 640;
const HEIGHT = 220;
const MARGIN = { top: 12, right: 96, bottom: 28, left: 56 };

// Multi-series SVG line chart: one y axis, a legend when there are two or more
// series, direct end labels, and a crosshair tooltip on hover.
export function LineChart({ title, series, formatValue, yMax, emptyText }: LineChartProps) {
  const [hoverX, setHoverX] = useState<number | null>(null);
  const all = series.flatMap((s) => s.points);

  const xs = all.map((p) => p.x);
  const ticks = niceTicks(yMax ?? Math.max(0, ...all.map((p) => p.y)));
  const x = linearScale([Math.min(...xs), Math.max(...xs)], [MARGIN.left, WIDTH - MARGIN.right]);
  const y = linearScale([0, ticks[ticks.length - 1]], [HEIGHT - MARGIN.bottom, MARGIN.top]);

  if (all.length === 0) {
    return (
      <figure className="chart">
        <figcaption>{title}</figcaption>
        <p className="chart-empty">{emptyText ?? "Waiting for data…"}</p>
      </figure>
    );
  }

  const onMove = (event: MouseEvent<SVGRectElement>) => {
    const box = event.currentTarget.ownerSVGElement!.getBoundingClientRect();
    const svgX = ((event.clientX - box.left) / box.width) * WIDTH;
    setHoverX(x.domain[0] + ((svgX - x.range[0]) / (x.range[1] - x.range[0])) * (x.domain[1] - x.domain[0]));
  };

  const hovered =
    hoverX === null
      ? []
      : series.flatMap((s, i) => {
          const index = nearestIndex(s.points.map((p) => p.x), hoverX);
          return index < 0 ? [] : [{ series: s, slot: i + 1, point: s.points[index] }];
        });
  const showLegend = series.length >= 2;

  return (
    <figure className="chart">
      <figcaption>{title}</figcaption>
      {showLegend && (
        <ul className="legend" aria-label={`${title} legend`}>
          {series.map((s, i) => (
            <li key={s.id}>
              <span className="swatch" style={{ background: `var(--series-${i + 1})` }} />
              {s.label}
            </li>
          ))}
        </ul>
      )}
      <svg viewBox={`0 0 ${WIDTH} ${HEIGHT}`} role="img" aria-label={title}>
        {ticks.map((t) => (
          <g key={t}>
            <line className="grid" x1={MARGIN.left} x2={WIDTH - MARGIN.right} y1={y(t)} y2={y(t)} />
            <text className="axis" x={MARGIN.left - 8} y={y(t)} dy="0.32em" textAnchor="end">
              {formatValue(t)}
            </text>
          </g>
        ))}
        <text className="axis" x={MARGIN.left} y={HEIGHT - 8}>
          {formatClock(x.domain[0])}
        </text>
        <text className="axis" x={WIDTH - MARGIN.right} y={HEIGHT - 8} textAnchor="end">
          {formatClock(x.domain[1])}
        </text>

        {series.map((s, i) => {
          if (s.points.length === 0) return null;
          const path = s.points.map((p, j) => `${j ? "L" : "M"}${x(p.x)},${y(p.y)}`).join("");
          const last = s.points[s.points.length - 1];
          return (
            <g key={s.id} data-series={s.id}>
              <path className="line" d={path} style={{ stroke: `var(--series-${i + 1})` }} />
              {series.length <= 4 && (
                <text className="direct-label" x={x(last.x) + 8} y={y(last.y)} dy="0.32em">
                  {s.label}
                </text>
              )}
            </g>
          );
        })}

        {hoverX !== null && hovered.length > 0 && (
          <g className="crosshair">
            <line x1={x(hovered[0].point.x)} x2={x(hovered[0].point.x)} y1={MARGIN.top} y2={HEIGHT - MARGIN.bottom} />
            {hovered.map(({ series: s, slot, point }) => (
              <circle key={s.id} cx={x(point.x)} cy={y(point.y)} r={4} style={{ fill: `var(--series-${slot})` }} />
            ))}
          </g>
        )}
        <rect
          className="hit-area"
          x={MARGIN.left}
          y={MARGIN.top}
          width={WIDTH - MARGIN.left - MARGIN.right}
          height={HEIGHT - MARGIN.top - MARGIN.bottom}
          onMouseMove={onMove}
          onMouseLeave={() => setHoverX(null)}
        />
      </svg>
      {hovered.length > 0 && (
        <div className="tooltip" role="status">
          <strong>{formatClock(hovered[0].point.x)}</strong>
          {hovered.map(({ series: s, slot, point }) => (
            <span key={s.id}>
              <span className="swatch" style={{ background: `var(--series-${slot})` }} />
              {s.label}: {formatValue(point.y)}
            </span>
          ))}
        </div>
      )}
    </figure>
  );
}
