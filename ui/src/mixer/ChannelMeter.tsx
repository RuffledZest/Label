import { useLayoutEffect, useRef } from "react";
import { watchOnScreen } from "../components/onScreen";
import { transport, type TransportSnapshot } from "../state/transport";

const FLOOR_DB = -60;
const RELEASE_DB_PER_S = 24;
const STALE_MS = 120;
const toPosition = (db: number) => Math.min(1, Math.max(0, (db - FLOOR_DB) / -FLOOR_DB));

/**
 * Vertical stereo peak meter for one channel strip or track header. `read` picks this channel's
 * levels out of the transport store; animation runs outside React, and only while the meter is in sight.
 */
export function ChannelMeter({ read }: { read: (t: TransportSnapshot) => [number, number] | undefined }) {
  const meter = useRef<HTMLDivElement>(null);
  const covers = [useRef<HTMLDivElement>(null), useRef<HTMLDivElement>(null)];
  const readRef = useRef(read);
  readRef.current = read;

  // A layout effect: its cleanup runs in the same commit that removes the meter. A passive
  // effect's cleanup runs later, and a frame drawn in between found the bars already gone.
  useLayoutEffect(() => {
    const level = [FLOOR_DB, FLOOR_DB];
    let lastFrame = 0;
    let frame = 0;
    let inSight = true;

    const draw = (now: number) => {
      // Some 30 times a second, as often as levels arrive: a big song has many of these in sight.
      if (now - lastFrame < 30) {
        frame = requestAnimationFrame(draw);
        return;
      }
      const dt = lastFrame ? (now - lastFrame) / 1000 : 0;
      lastFrame = now;
      const t = transport.get();
      const peaks = now - t.at < STALE_MS ? readRef.current(t) : undefined;
      let resting = true;

      for (let ch = 0; ch < 2; ch++) {
        const cover = covers[ch].current;
        if (!cover) return; // unmounted
        const target = Math.max(FLOOR_DB, peaks?.[ch] ?? FLOOR_DB);
        level[ch] = target >= level[ch] ? target : Math.max(target, level[ch] - RELEASE_DB_PER_S * dt);
        cover.style.backgroundSize = `100% ${((1 - toPosition(level[ch])) * 100).toFixed(1)}%`;
        if (level[ch] > FLOOR_DB) resting = false;
      }

      frame = resting ? 0 : requestAnimationFrame(draw);
      if (resting) lastFrame = 0;
    };

    // At rest and silent, there's nothing to draw (a big song has hundreds of these).
    const off = transport.subscribe(() => {
      if (!frame && inSight && readRef.current(transport.get())?.some((db) => db > FLOOR_DB)) frame = requestAnimationFrame(draw);
    });
    const unwatch = watchOnScreen(meter.current!, (now) => {
      inSight = now;
      cancelAnimationFrame(frame);
      frame = now ? requestAnimationFrame(draw) : 0; // back in sight: from where it was, falling
    });
    return () => {
      off();
      unwatch();
      cancelAnimationFrame(frame);
    };
  }, []);

  return (
    <div className="channel-meter" ref={meter} aria-hidden="true">
      {[0, 1].map((ch) => (
        <div key={ch} className="channel-meter-bar">
          <div className="channel-meter-fill" />
          <div className="channel-meter-cover" ref={covers[ch]} />
        </div>
      ))}
    </div>
  );
}
