import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { formatBars, snap, type Grid, type Step } from "./time";

type Span = { start: number; end: number };

type Props = {
  range: Span | null;
  loop: boolean;
  punch: boolean;
  grid: Grid;
  pxPerSecond: number;
  step: Step;
  onSeek: (seconds: number) => void;
  onNotice: (message: string) => void;
};

const EDGE_PX = 6;
const DRAG_PX = 3;
const DOUBLE_CLICK_MS = 300; // a click on the range waits this long before toggling looping, in case it is a double-click
const REMOVE_BUTTON_MIN_PX = 36; // narrower ranges have no room for the × (double-click or Delete still remove them)
const MIN_RANGE = 0.25; // seconds; songend::minimumRange

type Drag = { kind: "create" | "move" | "start" | "end"; x0: number; t0: number; origin: Span | null; moved: boolean };

/** What the range does now, for its colour and title. */
export function rangeMode(loop: boolean, punch: boolean) {
  return loop ? "loop" : punch ? "punch" : "idle";
}

/**
 * The range, in the strip along the top of the ruler: drag there to set one (snaps to the grid,
 * Alt for free), drag its body to move it or an edge to resize it, click it to turn looping on or
 * off, × (on hover), double-click or Delete to remove it. Each change is one undo step. Looping
 * plays it; recording with looping on records one take per pass; punch records only inside it.
 */
export function RangeBar({ range, loop, punch, grid, pxPerSecond, step, onSeek, onNotice }: Props) {
  const strip = useRef<HTMLDivElement>(null);
  const drag = useRef<Drag | null>(null);
  const pendingClick = useRef<number | null>(null); // a single click's loop toggle, waiting to see if a second click follows
  const [preview, setPreview] = useState<Span | null>(null);

  useEffect(() => () => {
    if (pendingClick.current !== null) window.clearTimeout(pendingClick.current);
  }, []);
  const shown = preview ?? range;

  // The engine's range arrived: show it instead of the drag.
  useEffect(() => {
    if (!drag.current) setPreview(null);
  }, [range]);

  const timeAt = (e: React.PointerEvent, free: boolean) => {
    const rect = strip.current!.getBoundingClientRect();
    const t = Math.max(0, (e.clientX - rect.left) / pxPerSecond);
    return free ? t : snap(t, step);
  };

  const kindAt = (e: React.PointerEvent): Drag["kind"] => {
    if (!range) return "create";
    const rect = strip.current!.getBoundingClientRect();
    const x = e.clientX - rect.left;
    const [a, b] = [range.start * pxPerSecond, range.end * pxPerSecond];
    if (Math.abs(x - a) <= EDGE_PX) return "start";
    if (Math.abs(x - b) <= EDGE_PX) return "end";
    return x > a && x < b ? "move" : "create";
  };

  const spanFrom = (d: Drag, e: React.PointerEvent): Span => {
    const free = e.altKey;
    const t = timeAt(e, free);
    if (d.kind === "create") return { start: Math.min(d.t0, t), end: Math.max(d.t0, t) };
    const o = d.origin!;
    if (d.kind === "move") {
      const raw = Math.max(0, o.start + (timeAt(e, true) - d.t0));
      const start = free ? raw : snap(raw, step);
      return { start, end: start + (o.end - o.start) };
    }
    if (d.kind === "start") return { start: Math.min(t, o.end - MIN_RANGE), end: o.end };
    return { start: o.start, end: Math.max(t, o.start + MIN_RANGE) };
  };

  const commit = (span: Span | null) => {
    send(span ? { type: "transport.setRange", start: span.start, end: span.end } : { type: "transport.setRange" }).then((r) => {
      if (!r.ok) {
        setPreview(null);
        onNotice(r.error);
      }
    });
  };

  const mode = rangeMode(loop, punch);
  const description = shown ? t("Range {start} to {end}", { start: formatBars(shown.start, grid), end: formatBars(shown.end, grid) }) : "";
  const what =
    mode === "loop"
      ? t("Looping plays it; recording records a take per pass.")
      : mode === "punch"
        ? t("Punch: recording happens only inside it.")
        : t("Turn looping on to play it over and over, or punch to record only inside it.");

  return (
    <div
      ref={strip}
      className="range-strip"
      title={t("Drag here to set a range (Alt: free)")}
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        e.stopPropagation();
        e.currentTarget.setPointerCapture(e.pointerId);
        const kind = kindAt(e);
        drag.current = { kind, x0: e.clientX, t0: kind === "move" ? timeAt(e, true) : timeAt(e, e.altKey), origin: range, moved: false };
      }}
      onPointerMove={(e) => {
        const d = drag.current;
        if (!d) {
          const k = kindAt(e);
          e.currentTarget.style.cursor = k === "start" || k === "end" ? "ew-resize" : k === "move" ? "grab" : "";
          return;
        }
        if (!d.moved && Math.abs(e.clientX - d.x0) < DRAG_PX) return;
        d.moved = true;
        setPreview(spanFrom(d, e));
      }}
      onPointerUp={(e) => {
        const d = drag.current;
        drag.current = null;
        if (!d) return;
        if (!d.moved) {
          setPreview(null);
          // A click on the range turns looping on or off; a second click soon after makes it a
          // double-click, which removes the range instead. Elsewhere a click moves the playhead.
          if (d.kind === "move") {
            if (pendingClick.current !== null) {
              window.clearTimeout(pendingClick.current);
              pendingClick.current = null;
              commit(null);
            } else {
              pendingClick.current = window.setTimeout(() => {
                pendingClick.current = null;
                send({ type: "transport.setLoop", on: !loop });
              }, DOUBLE_CLICK_MS);
            }
          } else onSeek(timeAt(e, e.altKey));
          return;
        }
        const span = spanFrom(d, e);
        if (span.end - span.start < MIN_RANGE) return setPreview(null);
        setPreview(span);
        commit(span);
      }}
      onPointerCancel={() => {
        drag.current = null;
        setPreview(null);
      }}
      onDoubleClick={(e) => {
        // A double-click on the range removes it (and the first click's loop toggle never happens).
        if (!range || kindAt(e as unknown as React.PointerEvent) !== "move") return;
        if (pendingClick.current !== null) {
          window.clearTimeout(pendingClick.current);
          pendingClick.current = null;
        }
        commit(null);
      }}
    >
      {shown && (
        <div
          className="range"
          data-mode={mode}
          role="group"
          tabIndex={0}
          aria-label={`${description}. ${what}`}
          title={`${description}. ${what} ${t(loop ? "Drag to move, drag an edge to resize, click to turn looping off, double-click or × to remove." : "Drag to move, drag an edge to resize, click to turn looping on, double-click or × to remove.")}`}
          style={{ transform: `translateX(${shown.start * pxPerSecond}px)`, width: Math.max(2, (shown.end - shown.start) * pxPerSecond) }}
          onKeyDown={(e) => {
            if (e.key === "Delete" || e.key === "Backspace") {
              e.preventDefault();
              e.stopPropagation();
              commit(null);
            }
          }}
        >
          {!preview && (shown.end - shown.start) * pxPerSecond >= REMOVE_BUTTON_MIN_PX && (
            <button
              type="button"
              className="range-remove"
              aria-label={t("Remove range")}
              title={t("Remove range (Ctrl+Z brings it back)")}
              onPointerDown={(e) => e.stopPropagation()}
              onPointerUp={(e) => e.stopPropagation()}
              onClick={(e) => {
                e.stopPropagation();
                commit(null);
              }}
            >
              ×
            </button>
          )}
        </div>
      )}
    </div>
  );
}

/** The range across the lanes: a faint band with edges, in the range's colour. */
export function RangeShade({ range, loop, punch, pxPerSecond }: { range: Span | null; loop: boolean; punch: boolean; pxPerSecond: number }) {
  if (!range) return null;
  return (
    <div
      className="range-shade"
      data-mode={rangeMode(loop, punch)}
      style={{ transform: `translateX(${range.start * pxPerSecond}px)`, width: (range.end - range.start) * pxPerSecond }}
      aria-hidden="true"
    />
  );
}
