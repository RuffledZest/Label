import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { Gesture } from "../bridge/protocol";
import { beatSeconds, formatBars, snap, stepFrom, type Grid, type Step } from "./time";

type Props = {
  end: number;
  auto: boolean;
  loop: boolean;
  grid: Grid;
  pxPerSecond: number;
  step: Step;
  /** A click on the flag (no drag) moves the playhead there, like the rest of the ruler. */
  onSeek: (seconds: number) => void;
};

/**
 * The song's end marker, in the ruler: drag it (snaps to the grid, Alt for free), arrow keys
 * move it by a bar (Shift: a beat), double-click or Delete makes it automatic again (it then
 * follows the song, 4 s after the last clip). Playback loops back to the start, or stops, here.
 */
export function EndMarker({ end, auto, loop, grid, pxPerSecond, step, onSeek }: Props) {
  const [dragging, setDragging] = useState<number | null>(null);
  const grab = useRef(0); // pointer offset from the marker when grabbed, in px
  const held = useRef(false); // the pointer is down on the marker
  const moved = useRef(false); // ...and has moved it (a click alone changes nothing)
  const latest = useRef(end); // the dragged position, current even before React re-renders
  const shown = dragging ?? end;

  const move = (time: number, gesture?: Gesture) => {
    const clamped = Math.max(beatSeconds(grid), time);
    latest.current = clamped;
    if (gesture) setDragging(clamped);
    send({ type: "song.setEnd", time: clamped, gesture });
  };

  // After a drag, hold the dragged position until the engine's new end arrives, so the marker
  // never jumps back for a frame.
  useEffect(() => {
    if (!held.current) setDragging(null);
  }, [end]);

  const timeAt = (e: React.PointerEvent<HTMLDivElement>, offset = grab.current) => {
    const ruler = e.currentTarget.parentElement!.getBoundingClientRect();
    const seconds = Math.max(0, (e.clientX - offset - ruler.left) / pxPerSecond);
    return e.altKey ? seconds : snap(seconds, step);
  };

  const description = t(auto ? "Song end: {position} (automatic)" : "Song end: {position}", { position: formatBars(shown, grid) });

  return (
    <div
      className="end-marker"
      data-auto={auto}
      data-dragging={dragging !== null}
      style={{ transform: `translateX(${shown * pxPerSecond}px)` }}
      role="slider"
      tabIndex={0}
      aria-label={t("Song end")}
      aria-valuemin={0}
      aria-valuenow={Math.round(shown * 1000) / 1000}
      aria-valuetext={description}
      title={`${description}. ${loop ? t("Playback loops back to the start here.") : t("Playback stops here.")} ${t("Drag to move (Alt: free), double-click to make it automatic.")}`}
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        e.stopPropagation();
        e.currentTarget.setPointerCapture(e.pointerId);
        grab.current = e.clientX - e.currentTarget.getBoundingClientRect().left;
        held.current = true;
        moved.current = false;
      }}
      onPointerMove={(e) => {
        if (!held.current) return;
        const time = timeAt(e);
        if (Math.abs(time - (moved.current ? latest.current : end)) < 1e-6) return;
        move(time, moved.current ? "update" : "start");
        moved.current = true;
      }}
      onPointerUp={(e) => {
        if (!held.current) return;
        held.current = false;
        if (!moved.current) return onSeek(timeAt(e, 0));
        const final = latest.current;
        send({ type: "song.setEnd", time: final, gesture: "end" });
        if (Math.abs(final - end) < 1e-6) setDragging(null);
      }}
      onPointerCancel={() => {
        held.current = false;
        setDragging(null);
      }}
      onDoubleClick={(e) => {
        e.stopPropagation();
        setDragging(null);
        send({ type: "song.setEnd", time: null });
      }}
      onKeyDown={(e) => {
        // A bar (Shift: a beat) on the song's tempo map.
        const by: Step = e.shiftKey ? { beats: 1, grid } : { beats: grid.timeSignature[0], grid, bars: 1 };
        if (e.key === "ArrowRight" || e.key === "ArrowLeft") {
          e.preventDefault();
          e.stopPropagation();
          move(stepFrom(end, e.key === "ArrowRight" ? 1 : -1, by));
        } else if (e.key === "Delete" || e.key === "Backspace") {
          e.preventDefault();
          e.stopPropagation();
          send({ type: "song.setEnd", time: null });
        }
      }}
    >
      <span className="end-marker-flag">{t("End")}</span>
    </div>
  );
}

/** Everything after the song's end, dimmed (it doesn't play or export). */
export function PastEnd({ end, pxPerSecond, width }: { end: number; pxPerSecond: number; width: number }) {
  const left = end * pxPerSecond;
  return <div className="past-end" style={{ transform: `translateX(${left}px)`, width: Math.max(0, width - left) }} aria-hidden="true" />;
}
