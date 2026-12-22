import { t } from "../i18n/i18n";
import { useEffect, useRef } from "react";
import { POINTS_PER_SECOND, takes } from "../state/takes";

type Props = {
  trackId: string;
  pxPerSecond: number;
  /** Loop recording: the range it loops over. The lane shows the pass being recorded. */
  loopRange: { start: number; end: number } | null;
};

/** The take recording into a track, growing on its lane as audio comes in. Drawn straight to a
    canvas on every tick, so recording never re-renders the arrange view. */
export function LiveTake({ trackId, pxPerSecond, loopRange }: Props) {
  const box = useRef<HTMLDivElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  const label = useRef<HTMLSpanElement>(null);
  const scale = useRef(pxPerSecond);
  scale.current = pxPerSecond;
  const loop = useRef(loopRange);
  loop.current = loopRange;

  useEffect(() => {
    const paint = () => {
      const el = box.current!;
      const take = takes.get(trackId);
      el.hidden = !take;
      if (!take) return;

      const pps = scale.current;
      // Looping: only the current pass, starting again at the range's start each time round.
      const range = loop.current;
      const passLength = range && range.end - range.start >= 2 ? range.end - range.start : 0;
      const pass = passLength > 0 ? Math.floor(take.length / passLength) : 0;
      const skip = pass * passLength;
      const length = take.length - skip;
      const width = Math.max(2, length * pps);
      el.style.left = `${take.start * pps}px`;
      el.style.width = `${width}px`;
      label.current!.textContent = passLength > 0 ? t("Recording take {take}", { take: pass + 1 }) : t("Recording");

      const c = canvas.current!;
      const ratio = window.devicePixelRatio || 1;
      const height = el.clientHeight;
      c.width = Math.ceil(width * ratio);
      c.height = Math.ceil(height * ratio);
      c.style.width = `${width}px`;
      c.style.height = `${height}px`;

      const g = c.getContext("2d")!;
      g.scale(ratio, ratio);
      g.fillStyle = getComputedStyle(el).color;
      const mid = height / 2;
      const step = pps / POINTS_PER_SECOND;

      const first = Math.floor(skip * POINTS_PER_SECOND);
      for (let i = first; i < take.peaks.length; i++) {
        const h = Math.max(1, (take.peaks[i] ?? 0) * (height / 2 - 4));
        g.fillRect((i - first) * step, mid - h, Math.max(1, step - (step > 3 ? 1 : 0)), h * 2);
      }
    };

    paint();
    return takes.subscribe(paint);
  }, [trackId]);

  return (
    <div ref={box} className="live-take" hidden aria-label={t("Recording")} role="status">
      <span ref={label} className="live-take-label">{t("Recording")}</span>
      <canvas ref={canvas} aria-hidden="true" />
    </div>
  );
}
