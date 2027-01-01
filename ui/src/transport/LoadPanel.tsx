import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { AwakeReason, PluginLoad } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { HelpButton } from "../help/HelpButton";
import { awakeWords } from "./awake";
import { rankLoads, shownLatency, shownLoad } from "./loadFigures";

/** The most plugins it lists: the ones below use next to nothing. */
const MOST = 12;

type Props = { left: number; onTrack: (id: string) => void; onSettings: () => void; onClose: (refocus: boolean) => void };

/** Which instruments and effects use the most time, over the status bar's audio load. A row selects its
    track. Closes on Escape or a press elsewhere. */
export function LoadPanel({ left, onTrack, onSettings, onClose }: Props) {
  const ref = useRef<HTMLDivElement>(null);
  const [plugins, setPlugins] = useState<PluginLoad[] | null>(null);
  const [resting, setResting] = useState<string[]>([]);
  const [awake, setAwake] = useState<{ trackId: string; track: string; why: AwakeReason }[]>([]);

  useEffect(() => {
    let live = true;
    const ask = async () => {
      const reply = await send({ type: "audio.plugins" });
      if (!live || !reply.ok) return;
      setPlugins((before) => rankLoads(before ?? [], reply.plugins));
      setResting(reply.resting.map((r) => r.track));
      setAwake(reply.awake);
    };
    void ask();
    const timer = setInterval(() => void ask(), 1000);
    return () => {
      live = false;
      clearInterval(timer);
    };
  }, []);

  const close = useRef(onClose);
  close.current = onClose;
  useEffect(() => {
    ref.current?.focus();
    const press = (e: PointerEvent) => {
      const at = e.target as HTMLElement;
      // The button that opened it closes it by itself.
      if (!ref.current?.contains(at) && !at.closest?.(".status-load, .help-card")) close.current(false);
    };
    window.addEventListener("pointerdown", press, true);
    return () => window.removeEventListener("pointerdown", press, true);
  }, []);

  const shown = plugins?.slice(0, MOST) ?? [];
  const delayed = shown.some((p) => p.latencyMs >= 0.05);
  return (
    <div
      ref={ref}
      className="load-panel"
      role="dialog"
      aria-label={t("What uses the audio engine")}
      tabIndex={-1}
      style={{ left: `min(${left}px, calc(100vw - 22rem))` }}
      onKeyDown={(e) => {
        if (e.key !== "Escape") return;
        e.stopPropagation();
        onClose(true);
      }}
    >
      <div className="load-panel-head" aria-hidden="true">
        <span>{t("Instruments and effects")}</span>
        {delayed && <span>{t("Latency")}</span>}
        <span>{t("Load")}</span>
      </div>
      {plugins && !shown.length && <p className="load-panel-none">{t("No instruments or effects are on.")}</p>}
      <ul>
        {shown.map((p) => (
          <li key={p.id}>
            <button type="button" disabled={p.trackId === null} title={p.trackId === null ? undefined : t("Select its track")} onClick={() => p.trackId !== null && onTrack(p.trackId)}>
              <span className="load-panel-name">
                {p.name}
                <span>{p.trackId === null ? t("Master") : p.track}</span>
              </span>
              {delayed && <span className="load-panel-number">{shownLatency(p.latencyMs)}</span>}
              <span className="load-panel-number">{shownLoad(p.load)}</span>
              <span className="load-panel-bar" aria-hidden="true">
                <span style={{ transform: `scaleX(${Math.min(1, p.load)})` }} />
              </span>
            </button>
          </li>
        ))}
      </ul>
      {resting.length > 0 && (
        <p className="load-panel-note load-panel-resting">{t("Playing their kept sound to save time: {names}. Edit or play one and it plays live again.", { names: resting.join(", ") })}</p>
      )}
      {awake.length > 0 && (
        <div className="load-panel-note load-panel-awake">
          {t("Heavy tracks playing live:")}
          <ul>
            {awake.map((a) => (
              <li key={a.trackId}>{t("{track}: {reason}.", { track: a.track, reason: awakeWords(a.why) })}</li>
            ))}
          </ul>
        </div>
      )}
      <p className="load-panel-note">{t("Freezing a track, or a larger buffer, gives the rest more room.")}</p>
      <div className="load-panel-foot">
        <button type="button" className="text-button" onClick={onSettings}>
          {t("Audio Settings…")}
        </button>
        <HelpButton topic="load" />
      </div>
    </div>
  );
}
