import { useEffect, useRef, useState } from "react";
import { drawPeaks, loadPeaks } from "../arrange/peaks";
import { send, sendDroppedFiles } from "../bridge/client";
import type { Gesture, PluginState, SamplerSound } from "../bridge/protocol";
import { BROWSER_DRAG, draggedItem } from "../browser/items";
import { t } from "../i18n/i18n";
import { pitchName } from "../pitch/pitch";
import { type Handle, handlesOf, limitsOf, placed } from "./region";
import "./sampler.css";

const NOTES = Array.from({ length: 128 }, (_, i) => 127 - i);

/** The sampler's sound: its waveform with the part that plays, its root note, and how it plays. */
export function SamplerPanel({ plugin, sound: saved, trackId, onNotice }: {
  plugin: PluginState;
  sound: SamplerSound;
  /** The track it is on (to play it). */
  trackId: string | undefined;
  onNotice: (m: string) => void;
}) {
  const [over, setOver] = useState(false);
  const [loading, setLoading] = useState(false);
  // The user's own values while they drag; the engine's state wins otherwise.
  const [local, setLocal] = useState<Partial<SamplerSound>>({});
  useEffect(() => setLocal({}), [saved]);
  const sound = { ...saved, ...local };

  const change = (values: Partial<SamplerSound>, gesture?: Gesture) => {
    if (gesture) setLocal((l) => ({ ...l, ...values }));
    void send({ type: "plugin.setSound", id: plugin.id, ...values, gesture }).then((r) => !r.ok && onNotice(r.error));
  };
  const load = (paths?: string[]) => {
    setLoading(true);
    void send({ type: "plugin.loadSound", id: plugin.id, paths }).then((r) => {
      setLoading(false);
      if (!r.ok) onNotice(r.error);
      else if (r.warnings?.length) onNotice(r.warnings[0]);
    });
  };
  const play = () => trackId && void send({ type: "track.audition", id: trackId, pitch: sound.root, durationMs: 1000 }).then((r) => !r.ok && onNotice(r.error));

  /** What a drag would load; null when it's nothing for a sampler. */
  const dragged = (e: React.DragEvent): "files" | string | null => {
    if (e.dataTransfer.types.includes("Files")) return "files";
    const item = e.dataTransfer.types.includes(BROWSER_DRAG) ? draggedItem() : null;
    return item?.type === "file" && item.kind === "audio" ? item.path : null;
  };
  const drop = (e: React.DragEvent) => {
    setOver(false);
    const what = dragged(e);
    if (!what) return;
    e.preventDefault();
    e.stopPropagation();
    if (what !== "files") load([what]);
    else if (!sendDroppedFiles(e.dataTransfer.files, { soundOf: plugin.id })) onNotice(t("Drag and drop works in the app window. Use Load Sound instead."));
  };

  return (
    <div className="sampler" aria-busy={loading}>
      <div className="sampler-head">
        <span className="sampler-name" title={sound.name}>{sound.loaded ? sound.name : t("No sound yet")}</span>
        {sound.loaded && <button type="button" onClick={play} disabled={!trackId || sound.missing} title={t("Play the sound at its root note")}>{t("Play")}</button>}
        <button type="button" disabled={loading} onClick={() => load()} title={t("Choose an audio file. It is copied into the song.")}>
          {loading ? t("Loading…") : t("Load Sound…")}
        </button>
      </div>
      <div className="sampler-wave" data-over={over || undefined}
        onDragOver={(e) => {
          if (!dragged(e)) return;
          e.preventDefault();
          e.stopPropagation();
          e.dataTransfer.dropEffect = "copy";
          setOver(true);
        }}
        onDragLeave={(e) => !e.currentTarget.contains(e.relatedTarget as Node) && setOver(false)}
        onDrop={drop}>
        {sound.loaded && !sound.missing && sound.length > 0
          ? <Waveform sound={sound} onChange={change} />
          : <p>{sound.missing ? t("{name}'s file is missing, so the sampler is silent. Load a sound.", { name: sound.name }) : t("Drop a sound here: a note, a voice, anything. The keyboard plays it higher and lower.")}</p>}
      </div>
      <div className="sampler-options">
        <label title={t("The note that plays the sound as it was recorded")}>
          <span>{t("Root note")}</span>
          <select value={sound.root} onChange={(e) => change({ root: Number(e.target.value) })}>
            {NOTES.map((n) => <option key={n} value={n}>{pitchName(n)}</option>)}
          </select>
        </label>
        <label title={t("While a note is held, the part between the loop's handles goes round")}>
          <input type="checkbox" checked={sound.loop} disabled={sound.oneShot} onChange={(e) => change({ loop: e.target.checked })} />
          <span>{t("Loop")}</span>
        </label>
        <label title={t("The sound plays to its end however short the note is")}>
          <input type="checkbox" checked={sound.oneShot} onChange={(e) => change({ oneShot: e.target.checked })} />
          <span>{t("One-shot")}</span>
        </label>
      </div>
    </div>
  );
}

function Waveform({ sound, onChange }: { sound: SamplerSound; onChange: (values: Partial<SamplerSound>, gesture?: Gesture) => void }) {
  const box = useRef<HTMLDivElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  const { key, ready } = sound.peaks ?? { key: "", ready: false };

  useEffect(() => {
    if (!ready) return;
    let gone = false;
    const draw = () =>
      void loadPeaks(key).then((peaks) => {
        if (!gone && peaks && canvas.current) drawPeaks(canvas.current, peaks, 0, sound.length, getComputedStyle(canvas.current).color);
      });
    const observer = new ResizeObserver(draw); // draws once straight away
    observer.observe(canvas.current!);
    return () => {
      gone = true;
      observer.disconnect();
    };
  }, [key, ready, sound.length]);

  const at = handlesOf(sound);
  const percent = (seconds: number) => `${(100 * seconds) / sound.length}%`;
  const loops = sound.loop && !sound.oneShot;
  const handles: [Handle, string][] = [["start", t("Start")], ["end", t("End")], ...(loops ? ([["loopStart", t("Loop start")], ["loopEnd", t("Loop end")]] as [Handle, string][]) : [])];

  return (
    <div className="sampler-region" ref={box}>
      <canvas ref={canvas} aria-hidden="true" />
      <div className="sampler-outside" style={{ left: 0, width: percent(at.start) }} />
      <div className="sampler-outside" style={{ left: percent(at.end), right: 0 }} />
      {loops && <div className="sampler-loop" style={{ left: percent(at.loopStart), width: percent(at.loopEnd - at.loopStart) }} />}
      {handles.map(([handle, name]) => (
        <RegionHandle key={handle} handle={handle} name={name} sound={sound} left={percent(at[handle])} seconds={at[handle]} box={box} onChange={onChange} />
      ))}
    </div>
  );
}

/** One edge of the part or of the loop: dragged, or moved with the arrow keys (Shift: finer). */
function RegionHandle({ handle, name, sound, left, seconds, box, onChange }: {
  handle: Handle;
  name: string;
  sound: SamplerSound;
  left: string;
  seconds: number;
  box: React.RefObject<HTMLDivElement | null>;
  onChange: (values: Partial<SamplerSound>, gesture?: Gesture) => void;
}) {
  const grab = useRef<number | null>(null); // from the pointer to the handle, in pixels
  const [low, high] = limitsOf(sound, handle);
  const text = `${seconds.toFixed(3)} s`;
  const move = (e: React.PointerEvent, gesture: Gesture) => {
    const r = box.current!.getBoundingClientRect();
    onChange({ [handle]: placed(sound, handle, ((e.clientX + grab.current! - r.left) / r.width) * sound.length) }, gesture);
  };
  const finish = (e: React.PointerEvent) => {
    if (grab.current === null) return;
    move(e, "end");
    grab.current = null;
  };

  // Two at one place: on the right half the left one lies on top, the one that can still move away.
  return (
    <div className="sampler-handle" data-handle={handle} style={{ left, zIndex: handle.toLowerCase().endsWith("start") && seconds > sound.length / 2 ? 1 : undefined }} role="slider" tabIndex={0}
      aria-label={name} aria-valuemin={low} aria-valuemax={high} aria-valuenow={seconds} aria-valuetext={text} title={`${name}: ${text}`}
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        e.currentTarget.setPointerCapture(e.pointerId);
        const r = box.current!.getBoundingClientRect();
        grab.current = r.left + (seconds / sound.length) * r.width - e.clientX;
        onChange({ [handle]: seconds }, "start");
      }}
      onPointerMove={(e) => grab.current !== null && move(e, "update")}
      onPointerUp={finish}
      onPointerCancel={finish}
      onKeyDown={(e) => {
        const way = e.key === "ArrowRight" || e.key === "ArrowUp" ? 1 : e.key === "ArrowLeft" || e.key === "ArrowDown" ? -1 : 0;
        if (!way || e.ctrlKey || e.altKey || e.metaKey) return;
        e.preventDefault();
        e.stopPropagation();
        onChange({ [handle]: placed(sound, handle, seconds + way * (e.shiftKey ? 0.001 : 0.01)) });
      }} />
  );
}
