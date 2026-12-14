import { useState } from "react";
import { send } from "../bridge/client";
import { onePerPlugin, pluginMenuName } from "../settings/pluginName";
import type { AutomationMode, EffectType, Gesture, KnownPlugin, PluginState, ProjectState, SendState, TrackState } from "../bridge/protocol";
import { faderToDb } from "../automation/curve";
import { automatedLane, useAutomatedValue } from "../automation/useAutomatedValue";
import { AutomationToggle, masterOwner } from "../automation/AutomationLane";
import { Menu } from "../components/Menu";
import { ChannelMeter } from "./ChannelMeter";
import { EffectEditor } from "./EffectEditor";
import { PresetBar } from "./PresetBar";
import { Dialog } from "../components/Dialog";
import "./mixer.css";
import { LoudnessReadout } from "./LoudnessReadout";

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
};

/** The mixer: one strip per track plus the master, under the arrange view. */
export function Mixer({ project, effects, plugins, onClose, onNotice }: Props) {
  const [editing, setEditing] = useState<string | null>(null);
  const [presetsFor, setPresetsFor] = useState<string | null>(null);
  // Built-in effects open Label's editor; third-party plugins open their own window, or come
  // back if they crashed.
  const onEdit = (p: PluginState) =>
    p.crashed
      ? send({ type: "plugin.reload", id: p.id }).then((r) => !r.ok && onNotice(r.error))
      : p.external
        ? send({ type: "plugin.openEditor", id: p.id }).then((r) => !r.ok && onNotice(r.error))
        : setEditing(p.id);
  const insertProps: InsertProps = { effects, plugins, onEdit, onNotice, onPresets: (p) => setPresetsFor(p.id) };
  const allPlugins = [...project.tracks.flatMap((t) => t.plugins), ...project.master.plugins];
  const editingPlugin = allPlugins.find((p) => p.id === editing) ?? null;
  const presetsPlugin = allPlugins.find((p) => p.id === presetsFor) ?? null;
  const buses = project.tracks.filter((t) => t.kind === "bus");

  return (
    <section className="mixer" aria-label="Mixer">
      <header className="mixer-bar">
        <span className="mixer-title">Mixer</span>
        <span className="mixer-hint">Click an effect to edit it · double-click a fader or send for its default · X toggles the mixer</span>
        <button type="button" className="icon-button" aria-label="Close mixer (X)" title="Close (X)" onClick={onClose}>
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
            inserts={insertProps}
            folderSize={track.kind === "folder" ? project.tracks.filter((t) => t.parent === track.id).length : 0}
          />
        ))}
        <div className="strips-fill" aria-hidden="true" />
        <MasterStrip project={project} inserts={insertProps} />
      </div>

      {editingPlugin && <EffectEditor plugin={editingPlugin} tracks={project.tracks} onClose={() => setEditing(null)} onNotice={onNotice} />}
      {presetsPlugin && (
        <Dialog title={`${presetsPlugin.name}: presets`} onCancel={() => setPresetsFor(null)} actions={[{ label: "Done", kind: "primary", onClick: () => setPresetsFor(null) }]}>
          <PresetBar plugin={presetsPlugin} onNotice={onNotice} />
        </Dialog>
      )}
    </section>
  );
}

function TrackStrip({ track, buses, inserts, folderSize = 0 }: { track: TrackState; buses: TrackState[]; inserts: InsertProps; folderSize?: number }) {
  // While playing, automated controls follow their curves.
  const liveVolume = useAutomatedValue(automatedLane(track, track.automation.volume));
  const livePan = useAutomatedValue(automatedLane(track, track.automation.pan));
  const liveTrim = useAutomatedValue(automatedLane(track, track.automation.trim));
  const isFolder = track.kind === "folder";

  return (
    <div className="strip" data-kind={track.kind} data-in-folder={!!track.parent} style={{ "--track-colour": track.colour } as React.CSSProperties}>
      <div className="strip-name" title={track.name}>
        {track.name}
      </div>

      {isFolder ? (
        <>
          <div className="strip-spacer" />
          <div className="strip-spacer" />
          <div className="sends sends-bus" title="The tracks in this folder play through its pan, fader, mute and solo">
            Folder · {folderSize} track{folderSize === 1 ? "" : "s"}
          </div>
        </>
      ) : (
        <>
      <div className="strip-input">
        <label className="strip-automation" data-mode={track.automation.mode} title="Automation: Read plays the curves; Touch, Latch and Write record the controls you move while playing">
          <span className="sr-only">Automation mode for {track.name}</span>
          <select
            value={track.automation.mode}
            onChange={(e) => send({ type: "automation.setMode", trackId: track.id, mode: e.target.value as AutomationMode }).then((r) => !r.ok && inserts.onNotice(r.error))}
          >
            <option value="read">Read</option>
            <option value="touch">Touch</option>
            <option value="latch">Latch</option>
            <option value="write">Write</option>
          </select>
        </label>
        {/* Input trim, before the inserts (double-click: 0 dB). */}
        <div className="strip-trim" title="Input trim: the level going into the effects (double-click for 0 dB)">
          <Knob
            label={`Input trim for ${track.name}`}
            value={liveTrim ?? track.trimDb ?? 0}
            min={-24}
            max={24}
            reset={0}
            format={formatTrim}
            onChange={(db, gesture) => send({ type: "track.setTrim", id: track.id, db, gesture })}
          />
        </div>
      </div>

      <Inserts slots={track.plugins} target={track.id} {...inserts} />

      {track.kind === "bus" ? (
        <div className="sends sends-bus">Bus</div>
      ) : (
        <Sends track={track} buses={buses} onNotice={inserts.onNotice} />
      )}
        </>
      )}

      <Knob
        label={`Pan for ${track.name}`}
        value={livePan ?? track.pan}
        min={-1}
        max={1}
        reset={0}
        format={formatPan}
        onChange={(pan, gesture) => send({ type: "track.setPan", id: track.id, pan, gesture })}
      />

      <FaderWithMeter
        label={`Volume for ${track.name}`}
        db={liveVolume !== undefined ? faderToDb(liveVolume) : track.volumeDb}
        onChange={(db, gesture) => send({ type: "track.setVolume", id: track.id, db, gesture })}
        read={(t) => t.levels[track.id]}
      />

      <div className="strip-toggles">
        <button
          type="button"
          className="toggle toggle-mute"
          aria-pressed={track.mute}
          aria-label={`Mute ${track.name}`}
          onClick={() => send({ type: "track.setMute", id: track.id, on: !track.mute })}
        >
          M
        </button>
        <button
          type="button"
          className="toggle toggle-solo"
          aria-pressed={track.solo}
          aria-label={`Solo ${track.name}`}
          onClick={() => send({ type: "track.setSolo", id: track.id, on: !track.solo })}
        >
          S
        </button>
        {!isFolder && (
          <button
            type="button"
            className="toggle toggle-invert"
            aria-pressed={!!track.invert}
            aria-label={`Invert the phase of ${track.name}`}
            title="Phase invert: flips the track's waveform (for a mic that cancels another)"
            onClick={() => send({ type: "track.setInvert", id: track.id, on: !track.invert }).then((r) => !r.ok && inserts.onNotice(r.error))}
          >
            Ø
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
      <div className="strip-name">Master</div>
      <div className="strip-spacer" />
      <Inserts slots={project.master.plugins} target="master" {...inserts} />
      <LoudnessReadout />
      <div className="strip-spacer" />
      <FaderWithMeter
        label="Master volume"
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

function Inserts({ slots, target, effects, plugins, onEdit, onNotice, onPresets }: { slots: PluginState[]; target: string } & InsertProps) {
  return (
    <div className="inserts">
      {slots.map((p) => (
        <div key={p.id} className="insert" data-bypassed={!p.enabled} data-crashed={!!p.crashed}>
          <button
            type="button"
            className="insert-power"
            aria-pressed={p.enabled}
            aria-label={p.enabled ? `Bypass ${p.name}` : `Turn on ${p.name}`}
            title={p.enabled ? "Bypass" : "Turn on"}
            onClick={() => send({ type: "plugin.setEnabled", id: p.id, on: !p.enabled })}
          />
          <button
            type="button"
            className="insert-name"
            onClick={() => onEdit(p)}
            title={p.crashed ? `${p.name} crashed. Click to reload it` : p.external ? `Open ${p.name}` : `Edit ${p.name}`}
          >
            {p.name}
            {p.crashed && <span className="insert-crashed"> · crashed</span>}
          </button>
          {p.external ? (
            <Menu
              label={`${p.name} options`}
              buttonClassName="insert-remove insert-more"
              buttonContent="⋯"
              items={[
                p.crashed
                  ? { label: "Reload", onSelect: () => onEdit(p) }
                  : { label: "Open Window", onSelect: () => onEdit(p) },
                { label: "Presets and A/B…", onSelect: () => onPresets(p) },
                { separator: true },
                {
                  label: "Run inside Label (faster, no crash protection)",
                  checked: !p.isolated,
                  onSelect: () => send({ type: "plugin.setInside", id: p.id, inside: !!p.isolated }).then((r) => !r.ok && onNotice(r.error)),
                },
                { separator: true },
                { label: "Remove", onSelect: () => send({ type: "plugin.remove", id: p.id }) },
              ]}
            />
          ) : (
            <button type="button" className="insert-remove" aria-label={`Remove ${p.name}`} title="Remove" onClick={() => send({ type: "plugin.remove", id: p.id })}>
              ×
            </button>
          )}
        </div>
      ))}
      <Menu
        label="Add effect"
        buttonClassName="insert-add"
        buttonContent="+ Effect"
        items={[
          ...effects.map((e) => ({ label: e.name, onSelect: () => send({ type: "plugin.add", target, effect: e.id }) })),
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

/** Sends: one row per bus this track feeds (post-fader unless switched to Pre), plus a menu to add more. */
function Sends({ track, buses, onNotice }: { track: TrackState; buses: TrackState[]; onNotice: (m: string) => void }) {
  const fed = new Set(track.sends.map((s) => s.busId));
  const report = (r: { ok: boolean; error?: string }) => !r.ok && r.error && onNotice(r.error);

  return (
    <div className="sends">
      {track.sends.map((s) => (
        <SendRow key={s.id} send={s} track={track} busName={buses.find((b) => b.id === s.busId)?.name ?? "Missing bus"} trackName={track.name} />
      ))}
      <Menu
        label={`Add a send from ${track.name}`}
        buttonClassName="insert-add"
        buttonContent="+ Send"
        items={[
          ...buses.filter((b) => !fed.has(b.id)).map((b) => ({
            label: b.name,
            onSelect: () => send({ type: "send.add", trackId: track.id, busId: b.id }).then(report),
          })),
          ...(buses.some((b) => !fed.has(b.id)) ? [{ separator: true as const }] : []),
          { label: "New Bus", onSelect: () => send({ type: "send.add", trackId: track.id, newBus: true }).then(report) },
          { label: "New Reverb Bus", onSelect: () => send({ type: "send.add", trackId: track.id, newBus: true, effect: "reverb" }).then(report) },
        ]}
      />
    </div>
  );
}

const SEND_DEFAULT_DB = -6;

function SendRow({ send: s, track, busName, trackName }: { send: SendState; track: TrackState; busName: string; trackName: string }) {
  const [dragging, setDragging] = useState<number | null>(null);
  const live = useAutomatedValue(automatedLane(track, s.key));
  const shown = dragging ?? Math.max(MIN_DB, live !== undefined ? faderToDb(live) : s.levelDb);
  const set = (db: number, gesture: Gesture) => send({ type: "send.setLevel", id: s.id, db: db <= MIN_DB ? -100 : db, gesture });

  return (
    <div className="send">
      <div className="send-top">
        <span className="send-name" title={busName}>
          {busName}
        </span>
        <span className="send-value">{formatDb(shown)}</span>
        <button
          type="button"
          className="send-pre"
          aria-pressed={s.pre}
          aria-label={`Send to ${busName} before the fader`}
          title={s.pre ? "Pre-fader: the fader doesn't change what this sends (click for post-fader)" : "Post-fader: the fader turns this send down too (click for pre-fader)"}
          onClick={() => send({ type: "send.setPre", id: s.id, on: !s.pre })}
        >
          Pre
        </button>
        <button type="button" className="insert-remove send-remove" aria-label={`Remove the send to ${busName}`} title="Remove" onClick={() => send({ type: "send.remove", id: s.id })}>
          ×
        </button>
      </div>
      <input
        type="range"
        className="send-level"
        aria-label={`Send from ${trackName} to ${busName}`}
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
        onDoubleClick={() => set(SEND_DEFAULT_DB, "start")}
      />
    </div>
  );
}

/** Vertical fader (dB) beside a stereo meter. Local value while dragging. */
function FaderWithMeter(props: {
  label: string;
  db: number;
  onChange: (db: number, gesture: Gesture) => void;
  read: Parameters<typeof ChannelMeter>[0]["read"];
}) {
  const [dragging, setDragging] = useState<number | null>(null);
  const shown = dragging ?? Math.max(MIN_DB, props.db);
  const send = (db: number, gesture: Gesture) => props.onChange(db <= MIN_DB ? -100 : db, gesture);

  return (
    <div className="fader-area">
      <div className="fader-value">{formatDb(shown)}</div>
      <div className="fader-row">
        <input
          type="range"
          className="fader"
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
          onDoubleClick={() => send(0, "start")}
        />
        <ChannelMeter read={props.read} />
      </div>
    </div>
  );
}

/** A horizontal "knob" (slider) for pan-like controls; double-click resets. */
function Knob(props: {
  label: string;
  value: number;
  min: number;
  max: number;
  reset: number;
  format: (v: number) => string;
  onChange: (v: number, gesture: Gesture) => void;
}) {
  const [dragging, setDragging] = useState<number | null>(null);
  const shown = dragging ?? props.value;

  return (
    <label className="knob">
      <input
        type="range"
        aria-label={props.label}
        min={props.min}
        max={props.max}
        step={(props.max - props.min) / 200}
        value={shown}
        onPointerDown={() => {
          setDragging(shown);
          props.onChange(shown, "start");
        }}
        onChange={(e) => {
          const v = Number(e.target.value);
          setDragging(v);
          props.onChange(v, "update");
        }}
        onPointerUp={(e) => {
          props.onChange(Number((e.target as HTMLInputElement).value), "end");
          setDragging(null);
        }}
        onDoubleClick={() => props.onChange(props.reset, "start")}
      />
      <span className="knob-value">{props.format(shown)}</span>
    </label>
  );
}
