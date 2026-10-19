import { useEffect, useRef } from "react";
import { POINTS_PER_SECOND, takes } from "../state/takes";

/** The take recording into a track, growing on its lane as audio comes in. Drawn straight to a
    canvas on every tick, so recording never re-renders the arrange view. */
export function LiveTake({ trackId, pxPerSecond }: { trackId: string; pxPerSecond: number }) {
  const box = useRef<HTMLDivElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  const scale = useRef(pxPerSecond);
  scale.current = pxPerSecond;

  useEffect(() => {
    const paint = () => {
      const el = box.current!;
      const take = takes.get(trackId);
      el.hidden = !take;
      if (!take) return;

      const pps = scale.current;
      const width = Math.max(2, take.length * pps);
      el.style.left = `${take.start * pps}px`;
      el.style.width = `${width}px`;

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

      for (let i = 0; i < take.peaks.length; i++) {
        const h = Math.max(1, (take.peaks[i] ?? 0) * (height / 2 - 4));
        g.fillRect(i * step, mid - h, Math.max(1, step - (step > 3 ? 1 : 0)), h * 2);
      }
    };

    paint();
    return takes.subscribe(paint);
  }, [trackId]);

  return (
    <div ref={box} className="live-take" hidden aria-label="Recording" role="status">
      <span className="live-take-label">Recording</span>
      <canvas ref={canvas} aria-hidden="true" />
    </div>
  );
}
