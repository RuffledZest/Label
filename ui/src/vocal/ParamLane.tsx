import { useEffect, useRef, useState } from "react";
import { t } from "../i18n/i18n";
import type { CurveName, Note } from "../bridge/protocol";
import { applyStroke, eraseRange, Stroke, valueAt, type Point } from "./curves";
import { withAlpha } from "./VocalLayer";

export type LaneParam = Exclude<CurveName, "pitch">;

/** What each lane shows: its range, how a value reads, and the words at its ends. */
export const LANES: Record<LaneParam, { name: string; min: number; max: number; format: (v: number) => string; low: string; high: string }> = {
  volume: { name: "Volume", min: -24, max: 12, format: (v) => `${v > 0 ? "+" : ""}${v.toFixed(1)} dB`, low: "Quieter", high: "Louder" },
  gender: { name: "Gender", min: -1, max: 1, format: percent, low: "Younger", high: "Deeper" },
  tension: { name: "Tension", min: -1, max: 1, format: percent, low: "Soft", high: "Pressed" },
  breath: { name: "Breath", min: -1, max: 1, format: percent, low: "Clean", high: "Breathy" },
};

function percent(v: number) {
  return `${v > 0 ? "+" : ""}${Math.round(v * 100)}%`;
}

type Props = {
  param: LaneParam;
  points: Point[];
  notes: Note[];
  pxPerBeat: number;
  width: number;
  colour: string;
  scroller: React.RefObject<HTMLDivElement | null>;
  onCommit: (points: Point[], action: string) => void;
};

const PAD = 6;

/**
 * One expression curve under the piano roll, drawn with the pointer like a pen (Alt-drag or
 * right-drag returns a stretch to 0). The lane scrolls with the grid; faint bars mark where the
 * notes are, so you can see what you're shaping.
 */
export function ParamLane({ param, points, notes, pxPerBeat, width, colour, scroller, onCommit }: Props) {
  const lane = LANES[param];
  const canvas = useRef<HTMLCanvasElement>(null);
  const track = useRef<HTMLDivElement>(null);
  const [size, setSize] = useState({ width: 0, height: 0 });
  const [scrollLeft, setScrollLeft] = useState(0);
  const drawing = useRef<{ stroke: Stroke; erase: boolean; from: number; to: number } | null>(null);
  const [preview, setPreview] = useState<Point[] | null>(null);
  const [hover, setHover] = useState<{ x: number; value: number } | null>(null);
  const [tick, setTick] = useState(0);

  useEffect(() => {
    const el = scroller.current;
    const t = track.current;
    if (!el || !t) return;
    const sync = () => setScrollLeft(el.scrollLeft);
    const resize = () => setSize({ width: t.clientWidth, height: t.clientHeight });
    sync();
    resize();
    el.addEventListener("scroll", sync, { passive: true });
    const observer = new ResizeObserver(resize);
    observer.observe(t);
    return () => {
      el.removeEventListener("scroll", sync);
      observer.disconnect();
    };
  }, [scroller]);

  // A committed stroke stays drawn until the song state brings the curve back.
  useEffect(() => setPreview(null), [points]);

  const yOf = (v: number) => PAD + ((lane.max - v) / (lane.max - lane.min)) * (size.height - 2 * PAD);
  const valueOf = (y: number) => {
    const v = lane.max - ((y - PAD) / Math.max(1, size.height - 2 * PAD)) * (lane.max - lane.min);
    return Math.max(lane.min, Math.min(lane.max, v));
  };

  useEffect(() => {
    const c = canvas.current;
    if (!c) return;
    const dpr = window.devicePixelRatio || 1;
    c.width = Math.round(size.width * dpr);
    c.height = Math.round(size.height * dpr);
    const ctx = c.getContext("2d");
    if (!ctx) return;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, size.width, size.height);

    // Where the notes are.
    ctx.fillStyle = "rgb(255 255 255 / 0.05)";
    for (const n of notes) ctx.fillRect(n.start * pxPerBeat - scrollLeft, 0, Math.max(1, n.length * pxPerBeat - 1), size.height);

    // 0: "as recorded".
    ctx.strokeStyle = "rgb(255 255 255 / 0.18)";
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(0, Math.round(yOf(0)) + 0.5);
    ctx.lineTo(size.width, Math.round(yOf(0)) + 0.5);
    ctx.stroke();

    // The curve, filled towards 0, sampled per pixel (0 outside its points, as the engine reads it).
    const d = drawing.current;
    let shown = preview ?? points;
    if (d && !d.erase) shown = applyStroke(points, d.stroke.points(pxPerBeat));
    if (d && d.erase) shown = eraseRange(points, d.from / pxPerBeat, d.to / pxPerBeat);

    const zero = yOf(0);
    ctx.beginPath();
    ctx.moveTo(0, zero);
    for (let x = 0; x <= size.width; x++) ctx.lineTo(x, yOf(valueAt(shown, (x + scrollLeft) / pxPerBeat)));
    ctx.lineTo(size.width, zero);
    ctx.closePath();
    ctx.fillStyle = withAlpha(colour, 0.28);
    ctx.fill();

    ctx.beginPath();
    for (let x = 0; x <= size.width; x++) {
      const y = yOf(valueAt(shown, (x + scrollLeft) / pxPerBeat));
      if (x) ctx.lineTo(x, y);
      else ctx.moveTo(x, y);
    }
    ctx.strokeStyle = withAlpha(colour, 0.95);
    ctx.lineWidth = 1.5;
    ctx.stroke();

    if (d?.erase) {
      ctx.fillStyle = "rgb(255 255 255 / 0.08)";
      ctx.fillRect(Math.min(d.from, d.to) - scrollLeft, 0, Math.abs(d.to - d.from), size.height);
    }
  }, [size, scrollLeft, points, preview, notes, pxPerBeat, colour, tick, param]);

  const pointer = (e: React.PointerEvent) => {
    const rect = track.current!.getBoundingClientRect();
    return { x: e.clientX - rect.left + scrollLeft, y: e.clientY - rect.top };
  };

  const onDown = (e: React.PointerEvent) => {
    if (e.button !== 0 && e.button !== 2) return;
    e.preventDefault();
    e.currentTarget.setPointerCapture(e.pointerId);
    const { x } = pointer(e);
    drawing.current = { stroke: new Stroke(), erase: e.altKey || e.button === 2, from: x, to: x };
    onMove(e);
  };

  const onMove = (e: React.PointerEvent) => {
    const { x, y } = pointer(e);
    const d = drawing.current;
    setHover({ x: x - scrollLeft, value: d?.erase ? 0 : valueOf(y) });
    if (!d) return;
    d.to = x;
    if (!d.erase) d.stroke.add(x, valueOf(y));
    setTick((t) => t + 1);
  };

  const onUp = () => {
    const d = drawing.current;
    drawing.current = null;
    if (!d) return;
    let next: Point[] | null = null;
    if (d.erase && Math.abs(d.to - d.from) >= 2) next = eraseRange(points, d.from / pxPerBeat, d.to / pxPerBeat);
    if (!d.erase) {
      const stroke = d.stroke.points(pxPerBeat);
      if (stroke.length >= 2) next = applyStroke(points, stroke);
    }
    if (!next) return setTick((t) => t + 1);
    setPreview(next);
    onCommit(next, d.erase ? `Reset ${lane.name}` : `Draw ${lane.name}`);
  };

  return (
    <div className="pr-lane-body">
      <div className="pr-lane-scale" aria-hidden="true">
        <span>{t(lane.high)}</span>
        <span>{t(lane.low)}</span>
      </div>
      <div
        ref={track}
        className="pr-lane-track"
        role="application"
        aria-label={t("{lane}: drag to draw; Alt-drag or right-drag to reset", { lane: t(lane.name) })}
        onPointerDown={onDown}
        onPointerMove={onMove}
        onPointerUp={onUp}
        onPointerLeave={() => !drawing.current && setHover(null)}
        onPointerCancel={() => {
          drawing.current = null;
          setTick((t) => t + 1);
        }}
        onContextMenu={(e) => e.preventDefault()}
        style={{ "--lane-width": `${width}px` } as React.CSSProperties}
      >
        <canvas ref={canvas} aria-hidden="true" />
        {hover && (
          <span className="pr-lane-readout" style={{ transform: `translateX(${Math.min(hover.x + 10, size.width - 72)}px)` }}>
            {lane.format(hover.value)}
          </span>
        )}
      </div>
    </div>
  );
}
