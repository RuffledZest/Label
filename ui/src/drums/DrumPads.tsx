import { useEffect, useRef, useState } from "react";
import { send, sendDroppedFiles } from "../bridge/client";
import type { DrumPad, Gesture, PluginState } from "../bridge/protocol";
import { BROWSER_DRAG, draggedItem } from "../browser/items";
import { t } from "../i18n/i18n";
import { useLivePlay } from "../transport/livePlay";
import { keyFor, padVelocity } from "../transport/typingKeys";
import { PadControls } from "./PadControls";
import { nextPad, padRows } from "./pads";
import "./drums.css";

/** The pad last chosen in each kit, so closing and opening its card comes back to it. */
const chosen = new Map<string, number>();

/** The drum sampler's sixteen pads: press one to hear and choose it, drop sounds on them, and
    set how the chosen one plays. */
export function DrumPads({ plugin, pads, trackId, onNotice, children }: {
  plugin: PluginState;
  pads: DrumPad[];
  /** The track the kit is on (to play its pads). */
  trackId: string | undefined;
  onNotice: (m: string) => void;
  /** The whole kit's knobs. */
  children: React.ReactNode;
}) {
  const [note, setNote] = useState(chosen.get(plugin.id) ?? pads[0].note);
  const [over, setOver] = useState<number | null>(null); // the pad under a drag
  const [loading, setLoading] = useState<number | null>(null);
  const root = useRef<HTMLDivElement>(null);
  const grid = useRef<HTMLDivElement>(null);
  const pad = pads.find((p) => p.note === note) ?? pads[0];

  // Controls show the user's own values while they drag; the engine's state wins otherwise.
  const [local, setLocal] = useState<Partial<DrumPad>>({});
  useEffect(() => setLocal({}), [plugin, note]);

  const choose = (next: number) => {
    // A name being typed is this pad's: leaving the field saves it, before its field goes.
    if (next !== note && document.activeElement instanceof HTMLInputElement && root.current?.contains(document.activeElement)) document.activeElement.blur();
    chosen.set(plugin.id, next);
    setNote(next);
  };

  // While the MIDI input plays this track (selected or armed), a pad is a key on it, held as long as
  // it's pressed, so it's recorded and captured too. Otherwise it's only heard.
  const live = useLivePlay();
  const pressed = useRef<number | null>(null);
  const letGo = () => {
    if (pressed.current !== null) send({ type: "midi.note", note: pressed.current, velocity: 0 });
    pressed.current = null;
  };
  useEffect(() => () => letGo(), []);
  const audition = (n: number, velocity: number) =>
    trackId && send({ type: "track.audition", id: trackId, pitch: n, velocity: Math.round(velocity * 127), durationMs: 400 }).then((r) => !r.ok && onNotice(r.error));
  const press = (n: number, velocity: number) => {
    letGo();
    if (!trackId || live.track !== trackId) return audition(n, velocity);
    pressed.current = n;
    send({ type: "midi.note", note: n, velocity }).then((r) => !r.ok && onNotice(r.error));
  };

  const change = (values: Partial<DrumPad>, gesture?: Gesture) => {
    if (gesture) setLocal((l) => ({ ...l, ...values }));
    send({ type: "plugin.setPad", id: plugin.id, note: pad.note, ...values, gesture }).then((r) => !r.ok && onNotice(r.error));
  };

  const load = (n: number, paths?: string[]) => {
    setLoading(n);
    send({ type: "plugin.loadPads", id: plugin.id, note: n, paths }).then((r) => {
      setLoading(null);
      if (!r.ok) onNotice(r.error);
      else if (r.warnings?.length) onNotice(r.warnings[0]);
    });
  };

  /** What a drag over a pad would put there; null when it's nothing for a pad. */
  const dragged = (e: React.DragEvent): "files" | string | null => {
    if (e.dataTransfer.types.includes("Files")) return "files";
    const item = e.dataTransfer.types.includes(BROWSER_DRAG) ? draggedItem() : null;
    return item?.type === "file" && item.kind === "audio" ? item.path : null;
  };

  const drop = (e: React.DragEvent, n: number) => {
    setOver(null);
    const what = dragged(e);
    if (!what) return;
    e.preventDefault();
    e.stopPropagation();
    choose(n);
    if (what !== "files") load(n, [what]);
    else if (!sendDroppedFiles(e.dataTransfer.files, { padOf: plugin.id, note: n })) onNotice(t("Drag and drop works in the app window. Use Load Sound instead."));
  };

  const onKeyDown = (e: React.KeyboardEvent) => {
    if (e.ctrlKey || e.altKey || e.metaKey || !e.key.startsWith("Arrow")) return;
    e.preventDefault();
    e.stopPropagation();
    const next = pads[nextPad(pads.indexOf(pad), e.key, pads.length)];
    choose(next.note);
    grid.current?.querySelector<HTMLElement>(`[data-note="${next.note}"]`)?.focus();
  };

  return (
    <div className="drum-kit" ref={root}>
      <div className="drum-kit-columns">
        <div className="drum-kit-all" role="group" aria-label={t("Whole kit")}>
          <h3 aria-hidden="true">{t("Whole kit")}</h3>
          {plugin.kit && (
            <select aria-label={t("Kit")} title={t("Which drums the pads play. Pads with a sound of yours keep it.")} value={plugin.kit.id}
              onChange={(e) => send({ type: "plugin.setKit", id: plugin.id, kit: e.target.value }).then((r) => !r.ok && onNotice(r.error))}>
              {plugin.kit.all.map((k) => <option key={k.id} value={k.id}>{k.name}</option>)}
            </select>
          )}
          {children}
        </div>
        <div className="drum-pads" ref={grid} role="group" aria-label={t("Drum pads")} onKeyDown={onKeyDown}>
          {padRows(pads).map((p) => (
            <button key={p.note} type="button" className="drum-pad" data-note={p.note} data-own={p.own} data-missing={p.missing}
              data-held={(live.track === trackId && live.held.includes(p.note)) || undefined}
              data-over={over === p.note || undefined} aria-pressed={p.note === pad.note} aria-busy={loading === p.note}
              tabIndex={p.note === pad.note ? 0 : -1}
              title={p.missing ? t("{name}: its file is missing, so it's silent. Load a sound or reset the pad.", { name: p.name }) : t("{name} (note {note}) · louder near the top · drop a sound here to use it", { name: p.name, note: p.note })}
              onPointerDown={(e) => {
                if (e.button !== 0) return;
                e.currentTarget.setPointerCapture(e.pointerId);
                const { top, height } = e.currentTarget.getBoundingClientRect();
                choose(p.note);
                press(p.note, padVelocity(1 - (e.clientY - top) / height));
              }}
              onLostPointerCapture={letGo}
              onClick={(e) => {
                if (e.detail !== 0) return; // the pointer already played it, when pressed
                choose(p.note);
                audition(p.note, 0.8);
              }}
              onDragOver={(e) => {
                if (!dragged(e)) return;
                e.preventDefault();
                e.stopPropagation();
                e.dataTransfer.dropEffect = "copy";
                setOver(p.note);
              }}
              onDragLeave={() => setOver((o) => (o === p.note ? null : o))}
              onDrop={(e) => drop(e, p.note)}>
              <span className="drum-pad-name">{p.name}</span>
              {p.missing && <span className="drum-pad-missing">{t("Missing")}</span>}
              {live.typing && live.track === trackId && <kbd className="drum-pad-key" aria-hidden="true">{keyFor(p.note, live.typing)}</kbd>}
            </button>
          ))}
        </div>
        <PadControls key={pad.note} pad={{ ...pad, ...local }} loading={loading !== null} onChange={change} onLoad={() => load(pad.note)}
          onReset={() => send({ type: "plugin.resetPad", id: plugin.id, note: pad.note }).then((r) => !r.ok && onNotice(r.error))} />
      </div>
    </div>
  );
}
