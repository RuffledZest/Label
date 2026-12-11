import { useRef } from "react";
import { gridLines, shortestBeatSeconds, snap, snapStep, type Grid } from "./time";

type Props = {
  grid: Grid;
  pxPerSecond: number;
  /** Visible content range in pixels (scroll offset and width). */
  viewLeft: number;
  viewWidth: number;
  onSeek: (seconds: number) => void;
};

/** Bar numbers along the top. Click or drag to move the playhead (snapped to the grid; Alt for free). */
export function Ruler({ grid, pxPerSecond, viewLeft, viewWidth, onSeek }: Props) {
  const ref = useRef<HTMLDivElement>(null);
  const beatsPerBar = grid.timeSignature[0];

  // Label every bar, or every Nth bar when zoomed out so labels never collide (at the song's
  // fastest tempo, where bars are shortest).
  let every = 1;
  while (shortestBeatSeconds(grid) * beatsPerBar * every * pxPerSecond < 40) every *= 2;

  // Bars on the tempo map, from just before the view to its end.
  const marks = gridLines(grid, Math.max(0, (viewLeft - 60) / pxPerSecond), (viewLeft + viewWidth) / pxPerSecond, beatsPerBar * every).map(
    (line) => ({ bar: Math.round(line.beat / beatsPerBar), time: line.time }),
  );

  const timeAt = (e: React.PointerEvent) => {
    const rect = ref.current!.getBoundingClientRect();
    const seconds = Math.max(0, (e.clientX - rect.left) / pxPerSecond);
    return e.altKey ? seconds : snap(seconds, snapStep(grid, pxPerSecond));
  };

  return (
    <div
      ref={ref}
      className="ruler"
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        e.currentTarget.setPointerCapture(e.pointerId);
        onSeek(timeAt(e));
      }}
      onPointerMove={(e) => {
        if (e.currentTarget.hasPointerCapture(e.pointerId)) onSeek(timeAt(e));
      }}
    >
      {marks.map((m) => (
        <span key={m.bar} className="ruler-mark" style={{ transform: `translateX(${m.time * pxPerSecond}px)` }}>
          {m.bar + 1}
        </span>
      ))}
    </div>
  );
}
