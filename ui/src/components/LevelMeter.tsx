import { useEffect, useRef } from "react";
import { on } from "../bridge/client";

const FLOOR_DB = -60;
const RELEASE_DB_PER_S = 24; // bar falls at a steady, readable rate (attack is instant)
const HOLD_MS = 1200; // peak marker waits, then falls
const HOLD_RELEASE_DB_PER_S = 18;
const READOUT_INTERVAL_MS = 100; // numbers flicker if updated every frame
const STALE_MS = 100; // engine sends ~30 events/s; longer silence means no signal

const SCALE_DB = [-60, -48, -36, -24, -12, -6, 0];

const toDb = (linear: number) => (linear > 0 ? 20 * Math.log10(linear) : -Infinity);
const toPosition = (db: number) => Math.min(1, Math.max(0, (db - FLOOR_DB) / -FLOOR_DB));
const formatDb = (db: number) => (db <= FLOOR_DB ? "−∞" : db.toFixed(1).replace("-", "−"));

/**
 * Horizontal peak meter fed by "label.meter" events.
 * Animation runs outside React: the rAF loop writes transforms straight to the DOM
 * and stops itself once the meter has fallen to rest.
 */
export function LevelMeter() {
  const coverRef = useRef<HTMLDivElement>(null);
  const holdRef = useRef<HTMLDivElement>(null);
  const readoutRef = useRef<HTMLOutputElement>(null);

  useEffect(() => {
    let levelDb = FLOOR_DB;
    let holdDb = FLOOR_DB;
    let holdUntil = 0;
    let incomingDb = FLOOR_DB;
    let lastEventAt = 0;
    let lastFrame = 0;
    let lastReadout = 0;
    let frame = 0;

    const draw = (now: number) => {
      const dt = lastFrame ? (now - lastFrame) / 1000 : 0;
      lastFrame = now;

      // Events arrive slower than frames; hold the latest one until it goes stale.
      const targetDb = now - lastEventAt < STALE_MS ? incomingDb : FLOOR_DB;
      levelDb = targetDb >= levelDb ? targetDb : Math.max(targetDb, levelDb - RELEASE_DB_PER_S * dt);

      if (levelDb >= holdDb) {
        holdDb = levelDb;
        holdUntil = now + HOLD_MS;
      } else if (now > holdUntil) {
        holdDb = Math.max(levelDb, holdDb - HOLD_RELEASE_DB_PER_S * dt);
      }

      const level = toPosition(levelDb);
      const hold = toPosition(holdDb);
      coverRef.current!.style.transform = `scaleX(${1 - level})`;
      holdRef.current!.style.transform = `translateX(calc(${hold} * (100% - 2px)))`;
      holdRef.current!.style.opacity = hold > 0 ? "1" : "0";

      if (now - lastReadout > READOUT_INTERVAL_MS || holdDb <= FLOOR_DB) {
        readoutRef.current!.textContent = formatDb(holdDb);
        lastReadout = now;
      }

      const atRest = levelDb <= FLOOR_DB && holdDb <= FLOOR_DB;
      frame = atRest ? 0 : requestAnimationFrame(draw);
      if (atRest) lastFrame = 0;
    };

    const off = on("label.meter", ({ peak }) => {
      incomingDb = Math.max(FLOOR_DB, toDb(peak));
      lastEventAt = performance.now();
      if (!frame) frame = requestAnimationFrame(draw);
    });

    return () => {
      off();
      cancelAnimationFrame(frame);
    };
  }, []);

  return (
    <div className="meter">
      <div className="meter-header">
        <span className="meter-label" id="meter-label">
          Output peak
        </span>
        <span className="meter-readout">
          <output ref={readoutRef} aria-labelledby="meter-label">
            −∞
          </output>
          <span className="meter-unit">dBFS</span>
        </span>
      </div>

      <div className="meter-track" aria-hidden="true">
        <div className="meter-fill" />
        <div className="meter-cover" ref={coverRef} />
        <div className="meter-hold" ref={holdRef} />
      </div>

      <div className="meter-scale" aria-hidden="true">
        {SCALE_DB.map((db) => (
          <span key={db} style={{ left: `${toPosition(db) * 100}%` }}>
            {db === 0 ? "0" : String(db).replace("-", "−")}
          </span>
        ))}
      </div>
    </div>
  );
}
