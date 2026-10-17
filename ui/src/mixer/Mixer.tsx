import { useState } from "react";
import { send } from "../bridge/client";
import type { EffectType, Gesture, KnownPlugin, PluginState, ProjectState, TrackState } from "../bridge/protocol";
import { Menu } from "../components/Menu";
import { ChannelMeter } from "./ChannelMeter";
import { EffectEditor } from "./EffectEditor";
import "./mixer.css";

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

type InsertProps = { effects: EffectType[]; plugins: KnownPlugin[]; onEdit: (p: PluginState) => void; onNotice: (m: string) => void };

/** The mixer: one strip per track plus the master, under the arrange view. */
export function Mixer({ project, effects, plugins, onClose, onNotice }: Props) {
  const [editing, setEditing] = useState<string | null>(null);
  // Built-in effects open Label's editor; third-party plugins open their own window.
  const onEdit = (p: PluginState) =>
    p.external ? send({ type: "plugin.openEditor", id: p.id }).then((r) => !r.ok && onNotice(r.error)) : setEditing(p.id);
  const insertProps: InsertProps = { effects, plugins, onEdit, onNotice };
  const allPlugins = [...project.tracks.flatMap((t) => t.plugins), ...project.master.plugins];
  const editingPlugin = allPlugins.find((p) => p.id === editing) ?? null;

  return (
    <section className="mixer" aria-label="Mixer">
      <header className="mixer-bar">
        <span className="mixer-title">Mixer</span>
        <span className="mixer-hint">Click an effect to edit it · double-click a fader for 0 dB · X toggles the mixer</span>
        <button type="button" className="icon-button" aria-label="Close mixer (X)" title="Close (X)" onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
      </header>

      <div className="mixer-strips">
        {project.tracks.map((track) => (
          <TrackStrip key={track.id} track={track} inserts={insertProps} />
        ))}
        <MasterStrip project={project} inserts={insertProps} />
      </div>

      {editingPlugin && <EffectEditor plugin={editingPlugin} onClose={() => setEditing(null)} />}
    </section>
  );
}

function TrackStrip({ track, inserts }: { track: TrackState; inserts: InsertProps }) {
  return (
    <div className="strip" style={{ "--track-colour": track.colour } as React.CSSProperties}>
      <div className="strip-name" title={track.name}>
        {track.name}
      </div>

      <Inserts slots={track.plugins} target={track.id} {...inserts} />

      <Knob
        label={`Pan for ${track.name}`}
        value={track.pan}
        min={-1}
        max={1}
        reset={0}
        format={formatPan}
        onChange={(pan, gesture) => send({ type: "track.setPan", id: track.id, pan, gesture })}
      />

      <FaderWithMeter
        label={`Volume for ${track.name}`}
        db={track.volumeDb}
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
      </div>
    </div>
  );
}

function MasterStrip({ project, inserts }: { project: ProjectState; inserts: InsertProps }) {
  return (
    <div className="strip strip-master">
      <div className="strip-name">Master</div>
      <Inserts slots={project.master.plugins} target="master" {...inserts} />
      <div className="strip-spacer" />
      <FaderWithMeter
        label="Master volume"
        db={project.master.volumeDb}
        onChange={(db, gesture) => send({ type: "master.setVolume", db, gesture })}
        read={(t) => t.peakDb}
      />
      <div className="strip-toggles" />
    </div>
  );
}

function Inserts({ slots, target, effects, plugins, onEdit, onNotice }: { slots: PluginState[]; target: string } & InsertProps) {
  return (
    <div className="inserts">
      {slots.map((p) => (
        <div key={p.id} className="insert" data-bypassed={!p.enabled}>
          <button
            type="button"
            className="insert-power"
            aria-pressed={p.enabled}
            aria-label={p.enabled ? `Bypass ${p.name}` : `Turn on ${p.name}`}
            title={p.enabled ? "Bypass" : "Turn on"}
            onClick={() => send({ type: "plugin.setEnabled", id: p.id, on: !p.enabled })}
          />
          <button type="button" className="insert-name" onClick={() => onEdit(p)} title={p.external ? `Open ${p.name}` : `Edit ${p.name}`}>
            {p.name}
          </button>
          <button type="button" className="insert-remove" aria-label={`Remove ${p.name}`} title="Remove" onClick={() => send({ type: "plugin.remove", id: p.id })}>
            ×
          </button>
        </div>
      ))}
      <Menu
        label="Add effect"
        buttonClassName="insert-add"
        buttonContent="+ Effect"
        items={[
          ...effects.map((e) => ({ label: e.name, onSelect: () => send({ type: "plugin.add", target, effect: e.id }) })),
          ...(plugins.length ? [{ separator: true as const }] : []),
          ...plugins.map((p) => ({
            label: p.name,
            onSelect: () => send({ type: "plugin.add", target, plugin: p.id }).then((r) => !r.ok && onNotice(r.error)),
          })),
        ]}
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
