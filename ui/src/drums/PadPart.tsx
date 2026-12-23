import { useEffect, useRef, useState } from "react";
import { drawPeaks, loadPeaks } from "../arrange/peaks";
import type { DrumPad } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { type Handle, handlesOf, placed } from "../sampler/region";
import { viewOf } from "./pads";
import "../sampler/sampler.css";

type Part = { start: number; end: number };

/** The part of its file a pad plays: the waveform around it, with a handle at either end. */
export function PadPart({ pad, onChange }: { pad: DrumPad; onChange: (part: Partial<Part>) => void }) {
  const box = useRef<HTMLDivElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  // A drag is the window's own until it's let go: each change reads the file again.
  const [drag, setDrag] = useState<{ handle: "start" | "end"; seconds: number; grab: number; done?: boolean } | null>(null);
  // Let go, it stays where it was put until the engine says where it is (or, refused, that it isn't).
  useEffect(() => setDrag(null), [pad.start, pad.end]);
  useEffect(() => {
    if (!drag?.done) return;
    const timer = setTimeout(() => setDrag(null), 1000);
    return () => clearTimeout(timer);
  }, [drag]);
  const { key, ready } = pad.peaks ?? { key: "", ready: false };

  const region = (part: Part) => ({ length: pad.length, ...part, loop: false, loopStart: 0, loopEnd: 0, oneShot: true });
  const saved = region(pad);
  const [from, to] = viewOf(pad); // from the saved part, so it stays put under a drag
  const at = handlesOf(drag ? { ...saved, [drag.handle]: drag.seconds } : saved);

  useEffect(() => {
    if (!ready) return;
    let gone = false;
    const draw = () =>
      void loadPeaks(key).then((peaks) => {
        if (!gone && peaks && canvas.current) drawPeaks(canvas.current, peaks, from, to, getComputedStyle(canvas.current).color);
      });
    const observer = new ResizeObserver(draw); // draws once straight away
    observer.observe(canvas.current!);
    return () => {
      gone = true;
      observer.disconnect();
    };
  }, [key, ready, from, to]);

  const percent = (seconds: number) => `${(100 * (seconds - from)) / (to - from)}%`;
  const change = (handle: "start" | "end", seconds: number) => {
    // The file's end is kept as 0, "as far as it goes".
    const next = handle === "end" && seconds >= pad.length ? 0 : seconds;
    if (next !== pad[handle]) onChange({ [handle]: next });
    return next !== pad[handle];
  };
  const under = (e: React.PointerEvent, handle: Handle, grab: number) => {
    const r = box.current!.getBoundingClientRect();
    return placed(saved, handle, Math.min(to, Math.max(from, from + ((e.clientX + grab - r.left) / r.width) * (to - from))));
  };

  return (
    <div className="sampler-wave pad-part" title={t("The part of the file this pad plays. Drag its ends.")}>
      <div className="sampler-region" ref={box}>
        <canvas ref={canvas} aria-hidden="true" />
        <div className="sampler-outside" style={{ left: 0, width: percent(at.start) }} />
        <div className="sampler-outside" style={{ left: percent(at.end), right: 0 }} />
        {(["start", "end"] as const).map((handle) => {
          const name = handle === "start" ? t("Start") : t("End");
          const seconds = at[handle];
          const text = `${seconds.toFixed(3)} s`;
          return (
            <div key={handle} className="sampler-handle" data-handle={handle} role="slider" tabIndex={0} title={`${name}: ${text}`}
              style={{ left: percent(seconds), zIndex: handle === "start" && seconds > (from + to) / 2 ? 1 : undefined }}
              aria-label={name} aria-valuemin={0} aria-valuemax={pad.length} aria-valuenow={seconds} aria-valuetext={text}
              onPointerDown={(e) => {
                if (e.button !== 0) return;
                e.currentTarget.setPointerCapture(e.pointerId);
                const r = box.current!.getBoundingClientRect();
                setDrag({ handle, seconds, grab: r.left + ((seconds - from) / (to - from)) * r.width - e.clientX });
              }}
              onPointerMove={(e) => drag?.handle === handle && !drag.done && setDrag({ ...drag, seconds: under(e, handle, drag.grab) })}
              onPointerUp={(e) => {
                if (drag?.handle !== handle || drag.done) return;
                const to = under(e, handle, drag.grab);
                setDrag(change(handle, to) ? { ...drag, seconds: to, done: true } : null);
              }}
              onPointerCancel={() => setDrag(null)}
              onKeyDown={(e) => {
                const way = e.key === "ArrowRight" || e.key === "ArrowUp" ? 1 : e.key === "ArrowLeft" || e.key === "ArrowDown" ? -1 : 0;
                if (!way || e.ctrlKey || e.altKey || e.metaKey) return;
                e.preventDefault();
                e.stopPropagation();
                change(handle, placed(saved, handle, seconds + way * (e.shiftKey ? 0.001 : 0.01)));
              }} />
          );
        })}
      </div>
    </div>
  );
}
