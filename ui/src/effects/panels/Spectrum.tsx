import { useLayoutEffect, useRef } from "react";
import { send } from "../../bridge/client";
import { transport } from "../../state/transport";
import { settle, spectrumPath } from "./curves";

const EVERY_MS = 50;
const GONE_DB = -110;

/** What the effect puts out now, by frequency, behind its curve. Asked for only while it is on screen
    and the song plays; drawn outside React, as the meters are. */
export function Spectrum({ id }: { id: string }) {
  const path = useRef<SVGPathElement>(null);

  useLayoutEffect(() => {
    let levels: number[] = [], shown: number[] = [];
    let frame = 0, last = 0, asked = 0, waiting = false, over = false;

    const draw = (now: number) => {
      frame = 0;
      if (over || !path.current) return;
      const { playing } = transport.get();

      if (!playing) levels = [];
      else if (!waiting && now - asked >= EVERY_MS) {
        asked = now;
        waiting = true;
        void send({ type: "plugin.spectrum", id }).then((r) => {
          waiting = false;
          levels = r.ok ? r.levels : [];
        });
      }

      shown = settle(shown, levels, last ? (now - last) / 1000 : 0);
      last = now;
      if (!playing && shown.every((db) => db < GONE_DB)) shown = [];
      path.current.setAttribute("d", spectrumPath(shown));
      if (playing || shown.length) frame = requestAnimationFrame(draw);
      else last = 0;
    };

    const start = () => {
      if (!frame && !over) frame = requestAnimationFrame(draw);
    };
    const off = transport.subscribe(start);
    start();
    return () => {
      over = true;
      off();
      cancelAnimationFrame(frame);
    };
  }, [id]);

  return <path className="own-spectrum" ref={path} aria-hidden="true" />;
}
