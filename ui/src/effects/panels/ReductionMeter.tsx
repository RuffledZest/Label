import { useLayoutEffect, useRef } from "react";
import { t } from "../../i18n/i18n";
import { transport } from "../../state/transport";

const SHOWN_DB = 24;
const FALL_DB_PER_S = 30;
const STALE_MS = 150;

/** How far an effect turns the sound down as it plays: a bar from the right, and the number.
    Drawn outside React, as the channel meters are. */
export function ReductionMeter({ id }: { id: string }) {
  const bar = useRef<HTMLDivElement>(null);
  const number = useRef<HTMLSpanElement>(null);

  useLayoutEffect(() => {
    let shown = 0, last = 0, frame = 0;

    const draw = (now: number) => {
      if (!bar.current || !number.current) return;
      const tick = transport.get();
      const down = now - tick.at < STALE_MS ? -(tick.reduction?.[id] ?? 0) : 0;
      const dt = last ? (now - last) / 1000 : 0;
      last = now;
      shown = Math.max(down, shown - FALL_DB_PER_S * dt, 0);
      bar.current.style.transform = `scaleX(${Math.min(1, shown / SHOWN_DB)})`;
      number.current.textContent = shown < 0.05 ? "0.0" : `−${shown.toFixed(1)}`;
      frame = shown > 0 ? requestAnimationFrame(draw) : 0;
      if (!frame) last = 0;
    };

    const off = transport.subscribe(() => {
      if (!frame) frame = requestAnimationFrame(draw);
    });
    return () => {
      off();
      cancelAnimationFrame(frame);
    };
  }, [id]);

  return (
    <div className="reduction" title={t("Gain reduction: how far it turns the sound down now")}>
      <span aria-hidden="true">GR</span>
      <div className="reduction-track" aria-hidden="true">
        <div className="reduction-bar" ref={bar} />
      </div>
      <span className="reduction-number" ref={number} aria-label={t("Gain reduction in dB")}>0.0</span>
    </div>
  );
}
