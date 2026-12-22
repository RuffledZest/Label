import { useEffect, useRef, useState } from "react";
import { t } from "../i18n/i18n";
import { applyStroke, eraseRange, Stroke, type Point } from "./curves";
import { basePitchAt, FRAME_SECONDS, type VocalView } from "./view";

type Props = {
  /** "under" the notes: the waveform. "over" them: the pitch lines and the pitch pen. */
  part: "under" | "over";
  view: VocalView | null;
  /** Timeline seconds <-> beats of the clip's content (the grid's x axis). */
  toBeat: (seconds: number) => number;
  toSeconds: (beat: number) => number;
  pxPerBeat: number;
  /** px per semitone row; pitch p sits on the middle of row (127 - p). */
  row: number;
  width: number;
  height: number;
  scroller: React.RefObject<HTMLDivElement | null>;
  /** Space taken by the keyboard (left) and ruler (top) inside the scroller. */
  insetLeft: number;
  insetTop: number;
  colour: string;
  /** "pitch": dragging draws the pitch line (Alt-drag returns it to automatic). */
  tool: "notes" | "pitch";
  pitch: Point[];
  onCommitPitch: (points: Point[], action: string) => void;
};

/** "#rrggbb" with an opacity, as canvas colours want it. */
export function withAlpha(hex: string, alpha: number) {
  const m = /^#?([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})/i.exec(hex);
  return m ? `rgb(${parseInt(m[1], 16)} ${parseInt(m[2], 16)} ${parseInt(m[3], 16)} / ${alpha})` : `rgb(255 255 255 / ${alpha})`;
}

const WAVE_BAND = 56; // px at the bottom of the view for the waveform
const MAX_CENTS = 1200;

/**
 * Draws what the vocal track sings over the piano roll: the rendered pitch line on the notes and
 * the voice's waveform along the bottom (like an audio clip's), and lets the pitch pen draw a new
 * line. Drawing covers only the visible part (a canvas the size of the view, following the
 * scroll), so long songs cost nothing extra.
 */
export function VocalLayer(props: Props) {
  const { view, pxPerBeat, row, scroller, tool } = props;
  const canvas = useRef<HTMLCanvasElement>(null);
  const [viewport, setViewport] = useState({ left: 0, top: 0, width: 0, height: 0 });
  /** The stroke being drawn, in absolute pitch for display (cents are worked out on release). */
  const drawing = useRef<{ stroke: Stroke; display: Stroke; erase: boolean; from: number; to: number } | null>(null);
  /** A finished stroke shown until the engine's new render arrives, so the line never jumps back. */
  const [pending, setPending] = useState<{ display: Point[]; erase: [number, number] | null } | null>(null);
  const [tick, setTick] = useState(0);
  const redraw = () => setTick((t) => t + 1);

  // Follow the scroller: the canvas covers exactly the visible grid. (A passive effect: this sits
  // inside the scroller, and React attaches the scroller's ref after its children's layout effects.)
  useEffect(() => {
    const el = scroller.current;
    if (!el) return;
    const update = () =>
      setViewport({
        left: el.scrollLeft,
        top: el.scrollTop,
        width: Math.max(0, el.clientWidth - props.insetLeft),
        height: Math.max(0, el.clientHeight - props.insetTop),
      });
    update();
    el.addEventListener("scroll", update, { passive: true });
    const observer = new ResizeObserver(update);
    observer.observe(el);
    return () => {
      el.removeEventListener("scroll", update);
      observer.disconnect();
    };
  }, [scroller, props.insetLeft, props.insetTop]);

  // A new render replaces the pending stroke.
  useEffect(() => setPending(null), [view]);

  useEffect(() => {
    const c = canvas.current;
    if (!c) return;
    const dpr = window.devicePixelRatio || 1;
    const w = Math.round(viewport.width * dpr);
    const h = Math.round(viewport.height * dpr);
    if (c.width !== w) c.width = w;
    if (c.height !== h) c.height = h;
    const ctx = c.getContext("2d");
    if (!ctx) return;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, viewport.width, viewport.height);

    const xOf = (seconds: number) => props.toBeat(seconds) * pxPerBeat - viewport.left;
    const yOf = (pitch: number) => (127.5 - pitch) * row - viewport.top;
    const framePx = Math.max(1, (props.toBeat(FRAME_SECONDS) - props.toBeat(0)) * pxPerBeat);

    if (view && props.part === "under") {
      // Waveform: min/max per frame, centred in a band along the bottom.
      const mid = viewport.height - WAVE_BAND / 2 - 4;
      const amp = WAVE_BAND / 2;
      ctx.fillStyle = withAlpha(props.colour, 0.3);
      for (const p of view) {
        for (let k = 0; k < p.frames; k++) {
          const x = xOf(p.start + k * FRAME_SECONDS);
          if (x < -framePx || x > viewport.width) continue;
          const lo = p.data[k * 4 + 2];
          const hi = p.data[k * 4 + 3];
          ctx.fillRect(x, mid - hi * amp, framePx, Math.max(1, (hi - lo) * amp));
        }
      }
    }

    if (props.part === "under") return;

    if (view) {
      // Pitch: the automatic line (dashed, while the pitch pen is out) and the sung line.
      const line = (index: number) => {
        for (const p of view) {
          ctx.beginPath();
          let started = false;
          for (let k = 0; k < p.frames; k++) {
            const x = xOf(p.start + k * FRAME_SECONDS);
            if (x < -framePx * 2 || x > viewport.width + framePx * 2) continue;
            const y = yOf(p.data[k * 4 + index]);
            if (started) ctx.lineTo(x, y);
            else ctx.moveTo(x, y);
            started = true;
          }
          ctx.stroke();
        }
      };
      ctx.lineJoin = "round";
      if (tool === "pitch") {
        ctx.setLineDash([3, 4]);
        ctx.lineWidth = 1;
        ctx.strokeStyle = "rgb(255 255 255 / 0.3)";
        line(0);
        ctx.setLineDash([]);
      }
      ctx.lineWidth = 1.5;
      ctx.strokeStyle = "rgb(255 255 255 / 0.8)";
      line(1);
    }

    // The stroke being drawn (or just drawn, until its render arrives).
    const d = drawing.current;
    const shown = d ? d.display.points(1) : pending?.display;
    const erase = d ? (d.erase ? ([d.from, d.to] as [number, number]) : null) : pending?.erase;
    if (erase) {
      ctx.fillStyle = "rgb(255 255 255 / 0.06)";
      ctx.fillRect(Math.min(...erase) - viewport.left, 0, Math.abs(erase[1] - erase[0]), viewport.height);
    } else if (shown && shown.length > 1) {
      ctx.beginPath();
      shown.forEach(([x, pitch], i) => (i ? ctx.lineTo(x - viewport.left, yOf(pitch)) : ctx.moveTo(x - viewport.left, yOf(pitch))));
      ctx.lineWidth = 2;
      ctx.strokeStyle = getComputedStyle(c).getPropertyValue("--accent") || "#4f8ff7";
      ctx.stroke();
    }
  }, [view, viewport, pxPerBeat, row, tool, pending, tick, props.colour, props.toBeat, props.part]);

  // ---- The pitch pen -------------------------------------------------------
  const point = (e: React.PointerEvent) => {
    const rect = (e.currentTarget as HTMLElement).getBoundingClientRect();
    return { x: e.clientX - rect.left, pitch: 127.5 - (e.clientY - rect.top) / row };
  };

  const onDown = (e: React.PointerEvent) => {
    if (e.button !== 0 && e.button !== 2) return;
    e.preventDefault();
    e.stopPropagation();
    e.currentTarget.setPointerCapture(e.pointerId);
    const { x } = point(e);
    drawing.current = { stroke: new Stroke(), display: new Stroke(), erase: e.altKey || e.button === 2, from: x, to: x };
    onMove(e);
  };

  const onMove = (e: React.PointerEvent) => {
    const d = drawing.current;
    if (!d || !view) return;
    const { x, pitch } = point(e);
    d.to = x;
    if (!d.erase) {
      // Stored relative to the automatic line, so the drawn shape follows the notes if they move.
      const base = basePitchAt(view, props.toSeconds(x / pxPerBeat));
      if (base !== null) {
        d.stroke.add(x, Math.max(-MAX_CENTS, Math.min(MAX_CENTS, (pitch - base) * 100)));
        d.display.add(x, pitch);
      }
    }
    redraw();
  };

  const onUp = () => {
    const d = drawing.current;
    drawing.current = null;
    if (!d) return;
    if (d.erase) {
      if (Math.abs(d.to - d.from) < 2) return redraw();
      setPending({ display: [], erase: [d.from, d.to] });
      props.onCommitPitch(eraseRange(props.pitch, d.from / pxPerBeat, d.to / pxPerBeat), "Reset Pitch");
      return;
    }
    const stroke = d.stroke.points(pxPerBeat);
    if (stroke.length < 2) return redraw();
    setPending({ display: d.display.points(1), erase: null });
    props.onCommitPitch(applyStroke(props.pitch, stroke), "Draw Pitch");
  };

  return (
    <>
      <canvas
        ref={canvas}
        className="pr-vocal-canvas"
        data-part={props.part}
        aria-hidden="true"
        style={{ transform: `translate(${viewport.left}px, ${viewport.top}px)`, width: viewport.width, height: viewport.height }}
      />
      {tool === "pitch" && props.part === "over" && (
        <div
          className="pr-pitch-surface"
          role="application"
          aria-label={t("Pitch pen: drag to draw the pitch line; Alt-drag or right-drag to return it to automatic")}
          style={{ width: props.width, height: props.height }}
          onPointerDown={onDown}
          onPointerMove={onMove}
          onPointerUp={onUp}
          onPointerCancel={() => {
            drawing.current = null;
            redraw();
          }}
          onContextMenu={(e) => e.preventDefault()}
        />
      )}
    </>
  );
}
