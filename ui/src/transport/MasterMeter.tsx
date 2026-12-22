import { useEffect, useRef } from "react";
import { t } from "../i18n/i18n";
import { transport } from "../state/transport";

const FLOOR_DB = -60;
const RELEASE_DB_PER_S = 24; // instant attack, steady readable fall
const HOLD_MS = 1200;
const HOLD_RELEASE_DB_PER_S = 18;
const STALE_MS = 120; // ticks stop when the engine goes quiet

const toPosition = (db: number) => Math.min(1, Math.max(0, (db - FLOOR_DB) / -FLOOR_DB));

/** Stereo master peak meter. Animated outside React, from the transport store. */
export function MasterMeter() {
  const covers = [useRef<HTMLDivElement>(null), useRef<HTMLDivElement>(null)];
  const holds = [useRef<HTMLDivElement>(null), useRef<HTMLDivElement>(null)];
  const clipRef = useRef<HTMLSpanElement>(null);

  useEffect(() => {
    const level = [FLOOR_DB, FLOOR_DB];
    const hold = [FLOOR_DB, FLOOR_DB];
    const holdUntil = [0, 0];
    let lastFrame = 0;
    let frame = 0;

    const draw = (now: number) => {
      const dt = lastFrame ? (now - lastFrame) / 1000 : 0;
      lastFrame = now;
      const t = transport.get();
      const fresh = now - t.at < STALE_MS;
      let resting = true;

      for (let ch = 0; ch < 2; ch++) {
        const target = fresh ? Math.max(FLOOR_DB, t.peakDb[ch]) : FLOOR_DB;
        level[ch] = target >= level[ch] ? target : Math.max(target, level[ch] - RELEASE_DB_PER_S * dt);

        if (level[ch] >= hold[ch]) {
          hold[ch] = level[ch];
          holdUntil[ch] = now + HOLD_MS;
        } else if (now > holdUntil[ch]) {
          hold[ch] = Math.max(level[ch], hold[ch] - HOLD_RELEASE_DB_PER_S * dt);
        }

        covers[ch].current!.style.transform = `scaleX(${1 - toPosition(level[ch])})`;
        const h = toPosition(hold[ch]);
        holds[ch].current!.style.transform = `translateX(calc(${h} * (100% - 2px)))`;
        holds[ch].current!.style.opacity = h > 0 ? "1" : "0";
        if (level[ch] > FLOOR_DB || hold[ch] > FLOOR_DB) resting = false;
      }

      clipRef.current!.dataset.on = String(Math.max(hold[0], hold[1]) >= -0.1);
      frame = resting ? 0 : requestAnimationFrame(draw);
      if (resting) lastFrame = 0;
    };

    const off = transport.subscribe(() => {
      if (!frame) frame = requestAnimationFrame(draw);
    });
    return () => {
      off();
      cancelAnimationFrame(frame);
    };
  }, []);

  return (
    <div className="master-meter" role="img" aria-label={t("Master output level")}>
      {[0, 1].map((ch) => (
        <div key={ch} className="master-meter-track">
          <div className="master-meter-fill" />
          <div className="master-meter-cover" ref={covers[ch]} />
          <div className="master-meter-hold" ref={holds[ch]} />
        </div>
      ))}
      <span className="master-meter-clip" ref={clipRef} data-on="false" title={t("Clip: output reached 0 dBFS")} />
    </div>
  );
}
