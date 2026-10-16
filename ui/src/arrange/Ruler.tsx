import { useRef } from "react";
import { barSeconds, snap, snapStep, type Grid } from "./time";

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
  const bar = barSeconds(grid);

  // Label every bar, or every Nth bar when zoomed out so labels never collide.
  let every = 1;
  while (bar * every * pxPerSecond < 40) every *= 2;

  const first = Math.max(0, Math.floor(viewLeft / pxPerSecond / bar / every) * every);
  const last = Math.ceil((viewLeft + viewWidth) / pxPerSecond / bar);
  const marks: number[] = [];
  for (let b = first; b <= last; b += every) marks.push(b);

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
      {marks.map((b) => (
        <span key={b} className="ruler-mark" style={{ transform: `translateX(${b * bar * pxPerSecond}px)` }}>
          {b + 1}
        </span>
      ))}
    </div>
  );
}
