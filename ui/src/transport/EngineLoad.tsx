import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { useIsPlaying } from "../state/transport";
import { type LoadView, readLoad, startCount } from "./loadFigures";
import "./engineLoad.css";

/** How often it asks the engine. */
const EVERY_MS = 1000;

/** The status bar's audio load: how much of its time the engine uses, and the gaps in the sound since
    playback started. Clicking it opens Settings, where a larger buffer gives the engine more time. */
export function EngineLoad({ onOpen }: { onOpen: () => void }) {
  const playing = useIsPlaying();
  const count = useRef(startCount());
  const [view, setView] = useState<LoadView>({ percent: 0, dropouts: 0, state: "ok" });

  useEffect(() => {
    if (playing) count.current = startCount();
  }, [playing]);

  useEffect(() => {
    let live = true;
    const ask = async () => {
      if (document.hidden) return;
      const reply = await send({ type: "audio.stats" });
      if (!live || !reply.ok) return;
      const next = readLoad(count.current, reply);
      count.current = next.count;
      setView((v) => (v.percent === next.view.percent && v.dropouts === next.view.dropouts && v.state === next.view.state ? v : next.view));
    };
    void ask();
    const timer = setInterval(() => void ask(), EVERY_MS);
    return () => {
      live = false;
      clearInterval(timer);
    };
  }, []);

  const what = view.dropouts > 0
    ? t("Gaps in the sound since you pressed play: {n}. A larger buffer in Settings, or freezing a track, gives Label more time.", { n: view.dropouts })
    : t("Audio load: how much of its time Label needs to make the sound. At 100% the sound breaks up.");

  return (
    <button type="button" className="status-midi status-load" data-state={view.state} onClick={onOpen} title={what} aria-label={`${t("Audio load")}: ${view.percent}%. ${view.dropouts > 0 ? what : ""}`}>
      <span className="status-load-bar" aria-hidden="true">
        <span style={{ transform: `scaleX(${view.percent / 100})` }} />
      </span>
      <span className="status-load-text">{view.percent}%</span>
      {view.dropouts > 0 && <span className="status-load-gaps">{t("Gaps: {n}", { n: view.dropouts })}</span>}
    </button>
  );
}
