import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { HelpButton } from "../help/HelpButton";
import { t } from "../i18n/i18n";
import { onePerPlugin, pluginMenuName } from "../settings/pluginName";
import type { AutomationMode, EffectType, Gesture, KnownPlugin, PluginState, ProjectState, SendState, TrackState } from "../bridge/protocol";
import { faderToDb } from "../automation/curve";
import { automatedLane, useAutomatedValue } from "../automation/useAutomatedValue";
import { AutomationToggle, masterOwner } from "../automation/AutomationLane";
import { atOnce } from "../components/gesture";
import { Knob } from "../components/Knob";
import { Menu } from "../components/Menu";
import { Range } from "../components/Range";
import { ChannelMeter } from "./ChannelMeter";
import { KindIcon } from "../components/KindIcon";
import { EffectEditor } from "./EffectEditor";
import { insertDropTarget, type InsertDrop, type StripBox } from "./insertDrop";
import { PresetBar } from "./PresetBar";
import { Dialog } from "../components/Dialog";
import { busesFor } from "./outputs";
import "./mixer.css";
import { LoudnessReadout } from "./LoudnessReadout";
import { clickName, movingWith } from "./faderGroup";
import { useMidiControl } from "./midiControl";

const MIN_DB = -60;
const MAX_DB = 6;
const formatDb = (db: number) => (db <= MIN_DB ? "−∞" : `${db > 0 ? "+" : db < 0 ? "−" : ""}${Math.abs(db).toFixed(1)}`);
const formatPan = (pan: number) => (Math.abs(pan) < 0.005 ? "C" : `${pan < 0 ? "L" : "R"}${Math.round(Math.abs(pan) * 100)}`);

type Props = {
  project: ProjectState;
  effects: EffectType[];
  /** Third-party effects (VST3). */
  plugins: KnownPlugin[];
  onClose: () => void;
  onNotice: (message: string) => void;
};

type InsertProps = {
  effects: EffectType[];
  plugins: KnownPlugin[];
  onEdit: (p: PluginState) => void;
  onNotice: (m: string) => void;
  /** A third-party plugin's presets and A/B (its own window is the plugin's: they live in a dialog). */
  onPresets: (p: PluginState) => void;
  /** A press on an effect's slot that may become a drag (to move it, or with Alt copy it). */
  onDragStart: (e: React.PointerEvent, p: PluginState, from: string) => void;
  /** True right after a drag ended: the release's click doesn't open the effect. */
  justDragged: () => boolean;
};

/** Each track's and bus's inserts section and slots, as laid out now (the master's chain isn't a track's). */
function stripBoxes(root: HTMLElement): StripBox[] {
  return [...root.querySelectorAll<HTMLElement>(".inserts[data-target]")].map((el) => {
    const r = el.getBoundingClientRect();
    return {
      target: el.dataset.target!,
      left: r.left,
      right: r.right,
      top: r.top,
      bottom: r.bottom,
      slots: [...el.querySelectorAll<HTMLElement>(".insert[data-plugin]")].map((slot) => {
        const s = slot.getBoundingClientRect();
        return { id: slot.dataset.plugin!, top: s.top, bottom: s.bottom, instrument: slot.dataset.instrument === "true" };
      }),
    };
  });
}

/** The mixer: one strip per track plus the master, under the arrange view. */
export function Mixer({ project, effects, plugins, onClose, onNotice }: Props) {
  const [editing, setEditing] = useState<string | null>(null);
  const [presetsFor, setPresetsFor] = useState<string | null>(null);
  /** Strips whose faders move together (Ctrl+click their names). */
  const [faderGroup, setFaderGroup] = useState<string[]>([]);
  // Built-in effects open Label's editor; third-party plugins open their own window, or come
  // back if they crashed.
  const onEdit = (p: PluginState) =>
    p.crashed
      ? send({ type: "plugin.reload", id: p.id }).then((r) => !r.ok && onNotice(r.error))
      : p.absent
        ? onNotice(t("{name} isn't available on this computer. Its settings are kept with the song.", { name: p.name }))
      : p.external
        ? send({ type: "plugin.openEditor", id: p.id }).then((r) => !r.ok && onNotice(r.error))
        : setEditing(p.id);
  // Dragging an effect: where it would land (a line across that strip), or null.
  const [drop, setDrop] = useState<InsertDrop | null>(null);
  const [dragging, setDragging] = useState(false);
  const [copying, setCopying] = useState(false);
  const section = useRef<HTMLElement>(null);
  const dragEndedAt = useRef(0);
  const cancelDrag = useRef<(() => void) | null>(null);
  // The mixer closing mid-drag (X) drops nothing.
  useEffect(() => () => cancelDrag.current?.(), []);
  const onDragStart = (e: React.PointerEvent, p: PluginState, from: string) => {
    if (e.button !== 0) return;
    const { pointerId, clientX: startX, clientY: startY } = e;
    let active = false;
    let target: InsertDrop | null = null;
    const finish = () => {
      cancelDrag.current = null;
      window.removeEventListener("keyup", onAlt, true);
      window.removeEventListener("pointermove", onMove);
      window.removeEventListener("pointerup", onUp);
      window.removeEventListener("pointercancel", onCancel);
      window.removeEventListener("keydown", onKey, true);
      window.removeEventListener("blur", finish);
      if (active) dragEndedAt.current = performance.now();
      setDrop(null);
      setDragging(false);
      setCopying(false);
    };
    // Holding Alt shows that the drop will put a copy.
    const onAlt = (ev: KeyboardEvent) => ev.key === "Alt" && setCopying(ev.type === "keydown");
    const onMove = (ev: PointerEvent) => {
      if (ev.pointerId !== pointerId) return;
      // The release went somewhere this window didn't hear (another app, a plugin's window).
      if (ev.buttons === 0) return finish();
      if (!active && Math.hypot(ev.clientX - startX, ev.clientY - startY) < 5) return;
      if (!active) {
        active = true;
        setDragging(true);
      }
      target = section.current ? insertDropTarget(stripBoxes(section.current), ev.clientX, ev.clientY, p.id, from) : null;
      setDrop(target);
      setCopying(ev.altKey);
    };
    const onUp = (ev: PointerEvent) => {
      if (ev.pointerId !== pointerId) return;
      const wasActive = active;
      finish();
      if (!wasActive || !target) return;
      const copy = ev.altKey;
      if (target.unchanged && !copy) return;
      send({ type: "plugin.move", id: p.id, target: target.target, index: target.index, copy }).then((r) => !r.ok && onNotice(r.error));
    };
    const onCancel = (ev: PointerEvent) => {
      if (ev.pointerId === pointerId) finish();
    };
    const onKey = (ev: KeyboardEvent) => {
      if (ev.key === "Alt") return onAlt(ev);
      if (ev.key !== "Escape" || !active) return;
      ev.preventDefault();
      ev.stopPropagation();
      target = null;
      finish();
    };
    cancelDrag.current = () => {
      target = null;
      finish();
    };
    window.addEventListener("pointermove", onMove);
    window.addEventListener("pointerup", onUp);
    window.addEventListener("pointercancel", onCancel);
    window.addEventListener("keydown", onKey, true);
    window.addEventListener("keyup", onAlt, true);
    window.addEventListener("blur", finish);
  };
  const justDragged = () => performance.now() - dragEndedAt.current < 300;
  const insertProps: InsertProps = { effects, plugins, onEdit, onNotice, onDragStart, justDragged, onPresets: (p) => setPresetsFor(p.id) };
  const allPlugins = [...project.tracks.flatMap((t) => t.plugins), ...project.master.plugins];
  const editingPlugin = allPlugins.find((p) => p.id === editing) ?? null;
  const presetsPlugin = allPlugins.find((p) => p.id === presetsFor) ?? null;
  const buses = project.tracks.filter((t) => t.kind === "bus");

  return (
    <section className="mixer" aria-label={t("Mixer")} ref={section} data-dragging={dragging || undefined}>
      <header className="mixer-bar">
        <span className="mixer-title">{t("Mixer")}</span>
        <span className="mixer-hint">
          {t("Click an effect to edit it · drag to move it (Alt: copy) · Ctrl+click names to move faders together · double-click a fader or send for its default · X toggles the mixer")}
        </span>
        <HelpButton topic="mixer" />
        <button type="button" className="icon-button" aria-label={t("Close mixer (X)")} title={t("Close (X)")} onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
      </header>

      {/* One grid for every strip, so a row (inserts, sends...) is as tall as the tallest strip
          needs and the faders line up across strips. The filler keeps Master at the right. */}
      <div className="mixer-strips" style={{ "--strip-count": project.tracks.length } as React.CSSProperties}>
        {project.tracks.map((track) => (
          <TrackStrip
            key={track.id}
            track={track}
            buses={buses}
            folder={project.tracks.find((other) => other.id === track.parent && !other.vca)?.name}
            inserts={insertProps}
            folderSize={track.kind === "folder" ? project.tracks.filter((other) => other.parent === track.id).length : 0}
            grouped={faderGroup.includes(track.id)}
            onNameClick={(additive) => setFaderGroup((g) => clickName(g, track.id, additive))}
            moveWith={movingWith(
              faderGroup,
              track.id,
              project.tracks.map((t) => t.id),
            )}
          />
        ))}
        <div className="strips-fill" aria-hidden="true" />
        <MasterStrip project={project} inserts={insertProps} />
      </div>

      {drop && (
        <div
          className="insert-drop-line"
          aria-hidden="true"
          data-copy={copying || undefined}
          style={{ top: drop.lineY - 1, left: drop.left + 4, width: drop.right - drop.left - 8 }}
        />
      )}

      {editingPlugin && <EffectEditor plugin={editingPlugin} tracks={project.tracks} songKey={project.key} onClose={() => setEditing(null)} onNotice={onNotice} />}
      {presetsPlugin && (
        <Dialog title={t("{name}: presets", { name: presetsPlugin.name })} onCancel={() => setPresetsFor(null)} actions={[{ label: t("Done"), kind: "primary", onClick: () => setPresetsFor(null) }]}>
          <PresetBar plugin={presetsPlugin} onNotice={onNotice} />
        </Dialog>
      )}
    </section>
  );
}

function TrackStrip({
  track,
  buses,
  folder,
  inserts,
  folderSize = 0,
  grouped = false,
  onNameClick,
  moveWith = null,
}: {
  track: TrackState;
  buses: TrackState[];
  /** The folder it plays into, by name (not a VCA: its tracks play past it). */
  folder?: string;
  inserts: InsertProps;
  folderSize?: number;
  /** Selected to move with other faders (Ctrl+click on the name). */
  grouped?: boolean;
  onNameClick?: (additive: boolean) => void;
  /** The faders this one's drag moves (itself included), or null when it moves alone. */
  moveWith?: string[] | null;
}) {
  // While playing, automated controls follow their curves.
  const liveVolume = useAutomatedValue(automatedLane(track, track.automation.volume));
  const livePan = useAutomatedValue(automatedLane(track, track.automation.pan));
  const liveTrim = useAutomatedValue(automatedLane(track, track.automation.trim));
  const isFolder = track.kind === "folder";

  return (
    <div
      className="strip"
      data-kind={track.kind}
      data-in-folder={!!track.parent}
      data-grouped={grouped || undefined}
      style={{ "--track-colour": track.colour } as React.CSSProperties}
    >
      <button
        type="button"
        className="strip-name"
        aria-pressed={grouped}
        title={t("{name} (Ctrl+click to select faders that move together)", { name: track.name })}
        onClick={(e) => onNameClick?.(e.ctrlKey || e.metaKey)}
      >
        <KindIcon track={track} />
        <span>{track.name}</span>
      </button>

      {isFolder ? (
        <>
          <div className="strip-spacer" />
          <div className="strip-spacer" />
          <div
            className="sends sends-bus"
            title={
              track.vca
                ? t("A VCA: its fader moves the faders of the tracks in it (their sends follow); they don't play through it")
                : t("The tracks in this folder play through its pan, fader, mute and solo")
            }
          >
            <span>
              {track.vca ? "VCA" : t("Folder")} · {folderSize === 1 ? t("1 track") : t("{count} tracks", { count: folderSize })}
            </span>
            {!track.vca && <Output track={track} buses={buses} onNotice={inserts.onNotice} />}
          </div>
        </>
      ) : (
        <>
      <div className="strip-input">
        <label className="strip-automation" data-mode={track.automation.mode} title={t("Automation: Read plays the curves; Touch, Latch and Write record the controls you move while playing")}>
          <span className="sr-only">{t("Automation mode for {name}", { name: track.name })}</span>
          <select
            value={track.automation.mode}
            onChange={(e) => send({ type: "automation.setMode", trackId: track.id, mode: e.target.value as AutomationMode }).then((r) => !r.ok && inserts.onNotice(r.error))}
          >
            <option value="read">{t("Read")}</option>
            <option value="touch">{t("Touch")}</option>
            <option value="latch">{t("Latch")}</option>
            <option value="write">{t("Write")}</option>
          </select>
        </label>
        {/* Input trim, before the inserts (double-click: 0 dB). */}
        <div
          className="strip-trim"
          inert={!!track.frozen}
          data-frozen={!!track.frozen}
          title={track.frozen ? frozenTitle() : t("Input trim: the level going into the effects (double-click for 0 dB)")}
        >
          <LinkedKnob
            label={t("Input trim for {name}", { name: track.name })}
            midiKey={track.automation.trim}
            value={liveTrim ?? track.trimDb ?? 0}
            min={-24}
            max={24}
            reset={0}
            format={formatTrim}
            onChange={(db, gesture) => send({ type: "track.setTrim", id: track.id, db, gesture })}
          />
        </div>
      </div>

      <Inserts slots={track.plugins} target={track.id} frozen={!!track.frozen} {...inserts} />

      {track.kind === "bus" ? (
        <div className="sends sends-bus">
          <span>{t("Bus")}</span>
          <Output track={track} buses={buses} folder={folder} onNotice={inserts.onNotice} />
        </div>
      ) : (
        <Sends track={track} buses={buses} folder={folder} onNotice={inserts.onNotice} />
      )}
        </>
      )}

      {track.vca ? (
        <div className="knob knob-none" title={t("A VCA has no pan: its tracks keep their own")}>
          {t("No pan")}
        </div>
      ) : (
      <LinkedKnob
        label={t("Pan for {name}", { name: track.name })}
        midiKey={track.automation.pan}
        value={livePan ?? track.pan}
        min={-1}
        max={1}
        reset={0}
        format={formatPan}
        onChange={(pan, gesture) => send({ type: "track.setPan", id: track.id, pan, gesture })}
      />
      )}

      <FaderWithMeter
        label={t("Volume for {name}", { name: track.name })}
        midiKey={track.automation.volume}
        db={liveVolume !== undefined ? faderToDb(liveVolume) : track.volumeDb}
        onChange={(db, gesture) =>
          send(moveWith ? { type: "mixer.moveFaders", ids: moveWith, id: track.id, db, gesture } : { type: "track.setVolume", id: track.id, db, gesture })
        }
        read={(t) => t.levels[track.id]}
      />

      <div className="strip-toggles">
        <button
          type="button"
          className="toggle toggle-mute"
          aria-pressed={track.mute}
          aria-label={t("Mute {name}", { name: track.name })}
          onClick={() => send({ type: "track.setMute", id: track.id, on: !track.mute })}
        >
          M
        </button>
        <button
          type="button"
          className="toggle toggle-solo"
          aria-pressed={track.solo}
          aria-label={t("Solo {name}", { name: track.name })}
          onClick={() => send({ type: "track.setSolo", id: track.id, on: !track.solo })}
        >
          S
        </button>
        {!isFolder && (
          <button
            type="button"
            className="toggle toggle-invert"
            aria-pressed={!!track.invert}
            aria-label={t("Invert the phase of {name}", { name: track.name })}
            title={t("Phase invert: flips the track's waveform (for a mic that cancels another)")}
            onClick={() => send({ type: "track.setInvert", id: track.id, on: !track.invert }).then((r) => !r.ok && inserts.onNotice(r.error))}
          >
            Ø
          </button>
        )}
        {isFolder && (
          <button
            type="button"
            className="toggle toggle-vca"
            aria-pressed={!!track.vca}
            aria-label={t("Make {name} a VCA", { name: track.name })}
            title={t("VCA: the folder's fader moves its tracks' faders (and their sends) instead of summing them")}
            onClick={() => send({ type: "folder.setVca", id: track.id, on: !track.vca }).then((r) => !r.ok && inserts.onNotice(r.error))}
          >
            VCA
          </button>
        )}
      </div>
    </div>
  );
}

const formatTrim = (db: number) => (Math.abs(db) < 0.05 ? "0 dB" : `${db > 0 ? "+" : ""}${db.toFixed(1)} dB`);

function MasterStrip({ project, inserts }: { project: ProjectState; inserts: InsertProps }) {
  const master = masterOwner(project);
  const liveVolume = useAutomatedValue(automatedLane(master, master.automation.volume));

  return (
    <div className="strip strip-master">
      <div className="strip-name">{t("Master")}</div>
      <div className="strip-spacer" />
      <Inserts slots={project.master.plugins} target="master" {...inserts} />
      <LoudnessReadout />
      <div className="strip-spacer" />
      <FaderWithMeter
        label={t("Master volume")}
        midiKey={master.automation.volume}
        db={liveVolume !== undefined ? faderToDb(liveVolume) : project.master.volumeDb}
        onChange={(db, gesture) => send({ type: "master.setVolume", db, gesture })}
        read={(t) => t.peakDb}
      />
      <div className="strip-toggles">
        <AutomationToggle track={master} onNotice={inserts.onNotice} />
      </div>
    </div>
  );
}

/** A frozen track's input stage and effects are locked (mixing step 8); the track header unfreezes it. */
const frozenTitle = () => t("Frozen: it plays a rendered file of its sound. Unfreeze it (the snowflake by its name) to change its effects.");

function Inserts({ slots, target, frozen = false, effects, plugins, onEdit, onNotice, onDragStart, justDragged, onPresets }: { slots: PluginState[]; target: string; frozen?: boolean } & InsertProps) {
  // Effects move by dragging their slot, within a track or bus or onto another one; the
  // instrument stays first, and the master's chain isn't a track's.
  const movable = (p: PluginState) => target !== "master" && !p.instrument && !p.midi;
  // After Alt+Up/Down the moved effect keeps the keyboard: the browser drops focus from an element
  // whose node moves (as in the track headers), so focus it again once the new order is here.
  const list = useRef<HTMLDivElement>(null);
  const refocus = useRef<{ id: string; order: string } | null>(null);
  const order = slots.map((s) => s.id).join(",");
  useLayoutEffect(() => {
    if (!refocus.current || refocus.current.order === order) return;
    const id = refocus.current.id;
    refocus.current = null;
    list.current?.querySelector<HTMLElement>(`.insert[data-plugin="${id}"] .insert-name`)?.focus();
  }, [order]);
  return (
    <div className="inserts" ref={list} data-target={target !== "master" ? target : undefined} inert={frozen} data-frozen={frozen} title={frozen ? frozenTitle() : undefined}>
      {slots.map((p) => (
        <div
          key={p.id}
          className="insert"
          data-plugin={p.id}
          data-instrument={!!p.instrument || !!p.midi}
          data-movable={movable(p) || undefined}
          data-bypassed={!p.enabled}
          data-crashed={!!p.crashed}
          onPointerDown={(e) => {
            if (!movable(p) || (e.target as HTMLElement).closest(".insert-power, .insert-remove, .insert-more")) return;
            onDragStart(e, p, target);
          }}
        >
          <button
            type="button"
            className="insert-power"
            aria-pressed={p.enabled}
            aria-label={p.enabled ? t("Bypass {name}", { name: p.name }) : t("Turn on {name}", { name: p.name })}
            title={p.enabled ? t("Bypass") : t("Turn on")}
            onClick={() => send({ type: "plugin.setEnabled", id: p.id, on: !p.enabled })}
          />
          <button
            type="button"
            className="insert-name"
            onClick={() => !justDragged() && onEdit(p)}
            onKeyDown={(e) => {
              // Alt+Up/Down moves it, as with tracks (the instrument stays first: the engine keeps it there).
              if (!e.altKey || !movable(p) || (e.key !== "ArrowUp" && e.key !== "ArrowDown")) return;
              e.preventDefault();
              e.stopPropagation();
              const at = slots.indexOf(p);
              const index = e.key === "ArrowUp" ? at - 1 : at + 1;
              if (index < 0 || index >= slots.length) return;
              refocus.current = { id: p.id, order };
              send({ type: "plugin.move", id: p.id, target, index }).then((r) => {
                if (r.ok) return;
                refocus.current = null;
                onNotice(r.error);
              });
            }}
            title={p.crashed ? t("{name} crashed. Click to reload it", { name: p.name }) : p.absent ? t("{name} isn't available on this computer. Its settings are kept with the song.", { name: p.name }) : p.external ? t("Open {name}", { name: p.name }) : t("Edit {name}", { name: p.name })}
          >
            {p.name}
            {p.crashed && <span className="insert-crashed"> {t("· crashed")}</span>}
            {p.absent && <span className="insert-crashed"> {t("· missing")}</span>}
          </button>
          {p.external ? (
            <Menu
              label={t("{name} options", { name: p.name })}
              buttonClassName="insert-remove insert-more"
              buttonContent="⋯"
              items={p.absent ? [{ label: t("Remove"), onSelect: () => send({ type: "plugin.remove", id: p.id }) }] : [
                p.crashed
                  ? { label: t("Reload"), onSelect: () => onEdit(p) }
                  : { label: t("Open Window"), onSelect: () => onEdit(p) },
                { label: t("Presets and A/B…"), onSelect: () => onPresets(p) },
                { separator: true },
                {
                  label: t("Run inside Label (faster, no crash protection)"),
                  checked: !p.isolated,
                  onSelect: () => send({ type: "plugin.setInside", id: p.id, inside: !!p.isolated }).then((r) => !r.ok && onNotice(r.error)),
                },
                { separator: true },
                { label: t("Remove"), onSelect: () => send({ type: "plugin.remove", id: p.id }) },
              ]}
            />
          ) : (
            <button type="button" className="insert-remove" aria-label={t("Remove {name}", { name: p.name })} title={t("Remove")} onClick={() => send({ type: "plugin.remove", id: p.id })}>
              ×
            </button>
          )}
        </div>
      ))}
      <Menu
        label={t("Add effect")}
        buttonClassName="insert-add"
        buttonContent={t("+ Effect")}
        items={[
          ...effects.filter((e) => !e.midi || plugins.some((p) => p.instrument)).map((e) => ({ label: e.name, onSelect: () => send({ type: "plugin.add", target, effect: e.id }) })),
          ...(plugins.length ? [{ separator: true as const }] : []),
          ...onePerPlugin(plugins).map((p, _, listed) => ({
            label: pluginMenuName(p, listed),
            onSelect: () => send({ type: "plugin.add", target, plugin: p.id }).then((r) => !r.ok && onNotice(r.error)),
          })),
        ]}
      />
    </div>
  );
}

/** Sends: one row per bus this track feeds (post-fader unless switched to Pre), plus a menu to add more,
    and where the track plays: the master, its folder or a bus. */
function Sends({ track, buses, folder, onNotice }: { track: TrackState; buses: TrackState[]; folder?: string; onNotice: (m: string) => void }) {
  const fed = new Set(track.sends.map((s) => s.busId));
  const report = (r: { ok: boolean; error?: string }) => !r.ok && r.error && onNotice(r.error);

  return (
    <div className="sends">
      {track.sends.map((s) => (
        <SendRow key={s.id} send={s} track={track} busName={buses.find((b) => b.id === s.busId)?.name ?? t("Missing bus")} trackName={track.name} />
      ))}
      <Menu
        label={t("Add a send from {name}", { name: track.name })}
        buttonClassName="insert-add"
        buttonContent={t("+ Send")}
        items={[
          ...buses.filter((b) => !fed.has(b.id)).map((b) => ({
            label: b.name,
            onSelect: () => send({ type: "send.add", trackId: track.id, busId: b.id }).then(report),
          })),
          ...(buses.some((b) => !fed.has(b.id)) ? [{ separator: true as const }] : []),
          { label: t("New Bus"), onSelect: () => send({ type: "send.add", trackId: track.id, newBus: true }).then(report) },
          { label: t("New Reverb Bus"), onSelect: () => send({ type: "send.add", trackId: track.id, newBus: true, effect: "reverb" }).then(report) },
        ]}
      />
      <Output track={track} buses={buses} folder={folder} onNotice={onNotice} />
    </div>
  );
}

/** Where a track, folder or bus plays: the master, its folder or a bus. */
function Output({ track, buses, folder, onNotice }: { track: TrackState; buses: TrackState[]; folder?: string; onNotice: (m: string) => void }) {
  const report = (r: { ok: boolean; error?: string }) => !r.ok && r.error && onNotice(r.error);
  const output = buses.find((b) => b.id === track.outputId);
  const playInto = (busId: string) => send({ type: "track.setOutput", id: track.id, busId }).then(report);

  return folder !== undefined ? (
    <div className="strip-output" title={t("Plays into its folder, {name}", { name: folder })}>
      <OutputArrow />
      <span>{folder}</span>
    </div>
  ) : (
    <Menu
      label={t("Where {track} plays: {output}", { track: track.name, output: output?.name ?? t("Master") })}
      buttonClassName="strip-output"
      buttonContent={
        <>
          <OutputArrow />
          <span>{output?.name ?? t("Master")}</span>
        </>
      }
      items={[
        { label: t("Master"), checked: !output, onSelect: () => playInto("") },
        ...busesFor(track, buses).map((b) => ({ label: b.name, checked: b === output, onSelect: () => playInto(b.id) })),
        { separator: true as const },
        { label: t("New Bus"), onSelect: () => send({ type: "track.setOutput", id: track.id, newBus: true }).then(report) },
      ]}
    />
  );
}

function OutputArrow() {
  return (
    <svg viewBox="0 0 16 16" aria-hidden="true">
      <path d="M3 8h9M9 4.5 12.5 8 9 11.5" />
    </svg>
  );
}

const SEND_DEFAULT_DB = -6;

function SendRow({ send: s, track, busName, trackName }: { send: SendState; track: TrackState; busName: string; trackName: string }) {
  const [dragging, setDragging] = useState<number | null>(null);
  const live = useAutomatedValue(automatedLane(track, s.key));
  const shown = dragging ?? Math.max(MIN_DB, live !== undefined ? faderToDb(live) : s.levelDb);
  const label = t("Send from {track} to {bus}", { track: trackName, bus: busName });
  const midi = useMidiControl(s.key, label);
  const set = (db: number, gesture: Gesture) => send({ type: "send.setLevel", id: s.id, db: db <= MIN_DB ? -100 : db, gesture });

  return (
    <div className="send">
      <div className="send-top">
        <span className="send-name" title={busName}>
          {busName}
        </span>
        <button
          type="button"
          className="send-pre"
          aria-pressed={s.pre}
          aria-label={t("Send to {bus} before the fader", { bus: busName })}
          title={s.pre ? t("Pre-fader: the fader doesn't change what this sends (click for post-fader)") : t("Post-fader: the fader turns this send down too (click for pre-fader)")}
          onClick={() => send({ type: "send.setPre", id: s.id, on: !s.pre })}
        >
          {t("Pre")}
        </button>
        <button type="button" className="insert-remove send-remove" aria-label={t("Remove the send to {bus}", { bus: busName })} title={t("Remove")} onClick={() => send({ type: "send.remove", id: s.id })}>
          ×
        </button>
      </div>
      <div className="send-amount">
        <Range
          className="send-level"
          {...midi}
          aria-label={label}
          min={MIN_DB}
          max={MAX_DB}
          step={0.1}
          value={shown}
          onPointerDown={() => {
            setDragging(shown);
            set(shown, "start");
          }}
          onChange={(e) => {
            const v = Number(e.target.value);
            setDragging(v);
            set(v, "update");
          }}
          onPointerUp={(e) => {
            set(Number((e.target as HTMLInputElement).value), "end");
            setDragging(null);
          }}
          onDoubleClick={() => atOnce((g) => set(SEND_DEFAULT_DB, g))}
        />
        <span className="send-value">{formatDb(shown)}</span>
      </div>
    </div>
  );
}

/** A knob a MIDI keyboard's control can move (midiKey: its automation key). */
function LinkedKnob({ midiKey, ...knob }: { midiKey?: string } & Omit<React.ComponentProps<typeof Knob>, "input">) {
  return <Knob {...knob} input={useMidiControl(midiKey, knob.label)} />;
}

/** The levels marked beside a fader, in dB. */
const FADER_MARKS = [6, 0, -6, -12, -24, -48];

/** Vertical fader (dB) beside a stereo meter. Local value while dragging. */
function FaderWithMeter(props: {
  label: string;
  /** Its automation key, for a MIDI keyboard's control. */
  midiKey?: string;
  db: number;
  onChange: (db: number, gesture: Gesture) => void;
  read: Parameters<typeof ChannelMeter>[0]["read"];
}) {
  const [dragging, setDragging] = useState<number | null>(null);
  const midi = useMidiControl(props.midiKey, props.label);
  const shown = dragging ?? Math.max(MIN_DB, props.db);
  const send = (db: number, gesture: Gesture) => props.onChange(db <= MIN_DB ? -100 : db, gesture);

  return (
    <div className="fader-area">
      <div className="fader-value">{formatDb(shown)}</div>
      <div className="fader-row">
        <div className="fader-scale" aria-hidden="true">
          {FADER_MARKS.map((db) => (
            <span key={db} className={Math.abs(db) === 6 ? "fader-mark-close" : undefined} data-zero={db === 0 || undefined} style={{ "--at": (db - MIN_DB) / (MAX_DB - MIN_DB) } as React.CSSProperties}>
              {Math.abs(db)}
            </span>
          ))}
        </div>
        <Range
          className="fader"
          {...midi}
          aria-label={props.label}
          min={MIN_DB}
          max={MAX_DB}
          step={0.1}
          value={shown}
          onPointerDown={() => {
            setDragging(shown);
            send(shown, "start");
          }}
          onChange={(e) => {
            const v = Number(e.target.value);
            setDragging(v);
            send(v, "update");
          }}
          onPointerUp={(e) => {
            send(Number((e.target as HTMLInputElement).value), "end");
            setDragging(null);
          }}
          onDoubleClick={() => atOnce((g) => send(0, g))}
        />
        <ChannelMeter read={props.read} />
      </div>
    </div>
  );
}
