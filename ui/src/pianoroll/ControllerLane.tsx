import { useEffect, useRef, useState } from "react";
import { t } from "../i18n/i18n";
import type { Note } from "../bridge/protocol";
import { withAlpha } from "../vocal/VocalLayer";
import { erase, heldAt, paint, type ControllerEvent, type LaneInfo } from "./controllers";

type Props = {
  info: LaneInfo;
  events: ControllerEvent[];
  notes: Note[];
  pxPerBeat: number;
  width: number;
  /** The piano roll's grid step (beats): a stroke puts one event on each line (finer on Pitch bend). */
  grid: number;
  colour: string;
  scroller: React.RefObject<HTMLDivElement | null>;
  onCommit: (events: ControllerEvent[], action: string) => void;
};

const PAD = 6;

/**
 * One controller lane under the piano roll (a CC or pitch bend), drawn with the pointer: a stroke
 * puts an event on each grid line it crosses (on Pitch bend, up to 32 a beat, so a bend sounds
 * smooth), Alt-drag or right-drag erases. The lane scrolls with
 * the grid; values hold until the next event, so it's drawn as steps.
 */
export function ControllerLane({ info, events, notes, pxPerBeat, width, grid, colour, scroller, onCommit }: Props) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const track = useRef<HTMLDivElement>(null);
  const [size, setSize] = useState({ width: 0, height: 0 });
  const [scrollLeft, setScrollLeft] = useState(0);
  const drawing = useRef<{ samples: ControllerEvent[]; erase: boolean; from: number; to: number } | null>(null);
  const [preview, setPreview] = useState<ControllerEvent[] | null>(null);
  const [hover, setHover] = useState<{ x: number; text: string } | null>(null);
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

  // A committed stroke stays drawn until the song state brings the lane back.
  useEffect(() => setPreview(null), [events]);

  const yOf = (v: number) => PAD + ((info.max - v) / (info.max - info.min)) * (size.height - 2 * PAD);
  const valueOf = (y: number) => {
    const v = info.max - ((y - PAD) / Math.max(1, size.height - 2 * PAD)) * (info.max - info.min);
    return Math.max(info.min, Math.min(info.max, v));
  };

  /** What the lane shows: the song's events, or a stroke or erase in progress over them. */
  const shownEvents = () => {
    const d = drawing.current;
    if (d && !d.erase && d.samples.length) return paint(events, d.samples, grid, info);
    if (d && d.erase) return erase(events, d.from, d.to);
    return preview ?? events;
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

    // The resting value (pitch bend's centre, a CC's usual default), dashed.
    ctx.strokeStyle = "rgb(255 255 255 / 0.18)";
    ctx.lineWidth = 1;
    ctx.setLineDash([3, 3]);
    ctx.beginPath();
    ctx.moveTo(0, Math.round(yOf(info.rest)) + 0.5);
    ctx.lineTo(size.width, Math.round(yOf(info.rest)) + 0.5);
    ctx.stroke();
    ctx.setLineDash([]);

    // The steps: each value held until the next event (nothing before the first).
    const shown = shownEvents();
    if (shown.length) {
      const base = yOf(info.min < 0 ? 0 : info.min);
      const xOf = (beat: number) => beat * pxPerBeat - scrollLeft;
      const path = new Path2D();
      const fill = new Path2D();
      shown.forEach(([beat, value], i) => {
        const x0 = xOf(beat);
        const x1 = i + 1 < shown.length ? xOf(shown[i + 1][0]) : size.width;
        const y = yOf(value);
        if (i === 0) path.moveTo(x0, y);
        else path.lineTo(x0, y);
        path.lineTo(x1, y);
        fill.rect(x0, Math.min(y, base), Math.max(0, x1 - x0), Math.abs(base - y));
      });
      ctx.fillStyle = withAlpha(colour, 0.22);
      ctx.fill(fill);
      ctx.strokeStyle = withAlpha(colour, 0.95);
      ctx.lineWidth = 1.5;
      ctx.stroke(path);

      // A dot on each event.
      ctx.fillStyle = withAlpha(colour, 1);
      for (const [beat, value] of shown) {
        const x = xOf(beat);
        if (x < -4 || x > size.width + 4) continue;
        ctx.beginPath();
        ctx.arc(x, yOf(value), 2.5, 0, Math.PI * 2);
        ctx.fill();
      }
    }

    const d = drawing.current;
    if (d?.erase) {
      ctx.fillStyle = "rgb(255 255 255 / 0.08)";
      ctx.fillRect(Math.min(d.from, d.to) * pxPerBeat - scrollLeft, 0, Math.abs(d.to - d.from) * pxPerBeat, size.height);
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [size, scrollLeft, events, preview, notes, pxPerBeat, colour, tick, info.key, grid]);

  const pointer = (e: React.PointerEvent) => {
    const rect = track.current!.getBoundingClientRect();
    return { beat: Math.max(0, (e.clientX - rect.left + scrollLeft) / pxPerBeat), y: e.clientY - rect.top, x: e.clientX - rect.left };
  };

  const onDown = (e: React.PointerEvent) => {
    if (e.button !== 0 && e.button !== 2) return;
    e.preventDefault();
    e.currentTarget.setPointerCapture(e.pointerId);
    const { beat } = pointer(e);
    drawing.current = { samples: [], erase: e.altKey || e.button === 2, from: beat, to: beat };
    onMove(e);
  };

  const onMove = (e: React.PointerEvent) => {
    const { beat, y, x } = pointer(e);
    const d = drawing.current;
    const value = d && !d.erase ? valueOf(y) : (heldAt(shownEvents(), beat) ?? null);
    setHover({ x, text: value === null ? "—" : info.format(d?.erase ? 0 : value) });
    if (!d) return;
    d.to = beat;
    if (!d.erase) d.samples.push([beat, valueOf(y)]);
    setTick((t) => t + 1);
  };

  const onUp = () => {
    const d = drawing.current;
    drawing.current = null;
    if (!d) return;
    const next = d.erase ? erase(events, d.from, d.to) : paint(events, d.samples, grid, info);
    if (sameEvents(next, events)) return setTick((t) => t + 1);
    setPreview(next);
    onCommit(next, d.erase ? `Erase ${info.name}` : `Draw ${info.name}`);
  };

  return (
    <div className="pr-lane-body">
      <div className="pr-lane-scale" aria-hidden="true">
        <span>{info.format(info.max)}</span>
        <span>{info.format(info.min)}</span>
      </div>
      <div
        ref={track}
        className="pr-lane-track"
        role="application"
        aria-label={t("{lane}: drag to draw; Alt-drag or right-drag to erase", { lane: t(info.name) })}
        data-lane={info.key}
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
            {hover.text}
          </span>
        )}
      </div>
    </div>
  );
}

function sameEvents(a: ControllerEvent[], b: ControllerEvent[]) {
  return a.length === b.length && a.every(([beat, value], i) => Math.abs(beat - b[i][0]) < 1e-6 && value === b[i][1]);
}
