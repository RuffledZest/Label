import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { ProjectState } from "../bridge/protocol";
import { formatBars, formatClock, tempoSegments, type Grid } from "../arrange/time";
import { Menu } from "../components/Menu";
import { useFit } from "../components/useFit";
import type { Actions } from "../state/actions";
import { keysFor, type CommandId, type KeyOverrides } from "../keys/keymap";
import { transport, useIsPlaying } from "../state/transport";
import { MasterMeter } from "./MasterMeter";
import "./transport.css";

type Props = {
  project: ProjectState;
  actions: Actions;
  /** The user's keyboard shortcuts (Settings → Shortcuts), for the menus and tooltips. */
  keys: KeyOverrides;
  hasSelection: boolean;
  mixerOpen: boolean;
  browserOpen: boolean;
  assistantOpen: boolean;
  onToggleAssistant: () => void;
};

/** The time signatures offered: the common ones, in the order musicians reach for them. */
const timeSignatures: [number, number][] = [[4, 4], [3, 4], [2, 4], [6, 8], [5, 4], [7, 8], [12, 8], [9, 8], [2, 2]];

export function TransportBar({ project, actions, keys, hasSelection, mixerOpen, browserOpen, assistantOpen, onToggleAssistant }: Props) {
  /** A command's first key now ("" when it has none). */
  const key = (id: CommandId) => keysFor(id, keys)[0] ?? "";
  const playing = useIsPlaying();
  const bar = useRef<HTMLElement>(null);
  useFit(bar, 4);
  const grid: Grid = { bpm: project.bpm, timeSignature: project.timeSignature, tempos: project.tempos, meters: project.timeSignatures };

  return (
    <header className="transport-bar" ref={bar}>
      {/* On the left, where the panel comes in. */}
      <IconButton label={`Browser: files, instruments and effects (${key("toggleBrowser")})`} pressed={browserOpen} className="toggle-button browser-button" onClick={actions.toggleBrowser}>
        <path d="M2.5 3.5h11v9h-11zM6.5 3.5v9" />
      </IconButton>
      <nav className="menus" aria-label="Menus">
        <Menu
          label="File"
          items={[
            { label: "New Song", shortcut: key("newSong"), onSelect: actions.newSong },
            { label: "New from Template…", onSelect: actions.newFromTemplate },
            { label: "Open Song…", shortcut: key("open"), onSelect: actions.open },
            { separator: true },
            { label: "Save", shortcut: key("save"), onSelect: actions.save },
            { label: "Save As…", shortcut: key("saveAs"), onSelect: actions.saveAs },
            { label: "Save as Template…", onSelect: actions.saveAsTemplate },
            { separator: true },
            { label: "Import…", shortcut: key("importAudio"), onSelect: actions.importAudio },
            { label: "Export…", shortcut: key("exportSong"), onSelect: actions.exportSong },
            { label: "Export MIDI…", onSelect: actions.exportMidi },
            { label: "Song Credits…", onSelect: actions.credits },
            { separator: true },
            { label: "Audio Settings…", shortcut: key("audioSettings"), onSelect: actions.audioSettings },
            { label: "Plugins…", onSelect: actions.plugins },
            { separator: true },
            { label: "Keyboard Shortcuts…", shortcut: key("shortcuts"), onSelect: actions.shortcuts },
            { label: "About Label", onSelect: actions.about },
          ]}
        />
        <Menu
          label="Edit"
          items={[
            { label: project.canUndo ? `Undo ${project.undoName}` : "Undo", shortcut: key("undo"), disabled: !project.canUndo, onSelect: actions.undo },
            { label: project.canRedo ? `Redo ${project.redoName}` : "Redo", shortcut: key("redo"), disabled: !project.canRedo, onSelect: actions.redo },
            { label: "Undo History…", shortcut: key("history"), onSelect: actions.history },
            { separator: true },
            { label: "Cut", shortcut: key("cut"), disabled: !hasSelection, onSelect: actions.cut },
            { label: "Copy", shortcut: key("copy"), disabled: !hasSelection, onSelect: actions.copy },
            { label: "Paste", shortcut: key("paste"), disabled: !project.canPaste, onSelect: actions.paste },
            { label: "Duplicate", shortcut: key("duplicate"), disabled: !hasSelection, onSelect: actions.duplicate },
            { separator: true },
            { label: "Split at Playhead", shortcut: key("split"), disabled: !hasSelection, onSelect: actions.split },
            { label: "Delete", shortcut: key("deleteClip"), disabled: !hasSelection, onSelect: actions.deleteClip },
            { separator: true },
            { label: "Select All Clips", shortcut: key("selectAll"), onSelect: actions.selectAll },
            { separator: true },
            { label: "Musical Typing", shortcut: key("musicalTyping"), onSelect: actions.musicalTyping },
            { label: "Capture MIDI", shortcut: key("captureMidi"), onSelect: actions.captureMidi },
            { label: "MIDI Panic (All Notes Off)", onSelect: actions.midiPanic },
          ]}
        />
      </nav>

      <div className="song">
        <span className="song-name" title={project.path ?? "Not saved yet"}>
          {project.name}
        </span>
        {project.dirty && <span className="song-edited">Edited</span>}
      </div>

      <div className="transport-controls" role="group" aria-label="Transport">
        <IconButton label="Go to start (Home)" onClick={actions.goToStart}>
          <path d="M3 3v10M13 3L6 8l7 5z" />
        </IconButton>
        <IconButton
          label={playing ? `Stop (${key("togglePlay")})` : `Play (${key("togglePlay")})`}
          pressed={playing}
          className="play-button"
          onClick={actions.togglePlay}
        >
          {playing ? <rect x="4" y="4" width="8" height="8" rx="1" /> : <path d="M5 3l8 5-8 5z" />}
        </IconButton>
        <IconButton
          label={project.recording ? `Stop recording (${key("record")} or ${key("togglePlay")})` : `Record into armed tracks (${key("record")})`}
          pressed={project.recording}
          className="record-button"
          onClick={actions.record}
        >
          <circle cx="8" cy="8" r="4.5" />
        </IconButton>
        <IconButton
          label={
            project.loop
              ? project.range
                ? `Looping the range on the ruler; recording records a take per pass (${key("toggleLoop")})`
                : `Looping: plays back to the start at the song's end (${key("toggleLoop")})`
              : `Loop off: stops at the song's end (${key("toggleLoop")})`
          }
          pressed={project.loop}
          className="toggle-button"
          onClick={actions.toggleLoop}
        >
          <path d="M3 7V6a2 2 0 012-2h7M10 2l2 2-2 2M13 9v1a2 2 0 01-2 2H4M6 14l-2-2 2-2" />
        </IconButton>
      </div>

      <Position grid={grid} />
      <div className="tempo-group">
        <Tempo grid={grid} />
        <Menu
          label="Time signature"
          buttonClassName="time-signature"
          buttonContent={`${project.timeSignature[0]}/${project.timeSignature[1]}`}
          items={timeSignatures.map(([n, d]) => ({
            label: `${n}/${d}`,
            checked: n === project.timeSignature[0] && d === project.timeSignature[1],
            onSelect: () => send({ type: "timeSignature.set", numerator: n, denominator: d }),
          }))}
        />
        <IconButton
          label={project.metronome ? `Metronome on (${key("toggleMetronome")})` : `Metronome off (${key("toggleMetronome")})`}
          pressed={project.metronome}
          className="toggle-button"
          onClick={actions.toggleMetronome}
        >
          <path d="M6.5 2h3l2.5 12H4zM8 10.5l4.5-6.5M5.5 10.5h5" />
        </IconButton>
        {/* Words, not icons: no icon says "count-in" or "punch" at a glance. */}
        <TextToggle
          label={project.countIn ? "Count-in on: a bar of clicks before recording" : "Count-in off: recording starts right away"}
          pressed={project.countIn}
          className="count-in"
          onClick={actions.toggleCountIn}
        >
          Count-in
        </TextToggle>
        <TextToggle
          label={
            project.punch
              ? project.range
                ? project.loop
                  ? "Punch on, but looping records the range pass by pass (turn looping off to punch)"
                  : "Punch on: recording happens only inside the range"
                : "Punch on: drag on the ruler's top strip to set the range to record in"
              : "Punch off: recording starts where you press record"
          }
          pressed={project.punch}
          className="punch"
          onClick={actions.togglePunch}
        >
          Punch
        </TextToggle>
        <TextToggle
          label={
            project.ripple
              ? "Ripple on: moving, trimming, deleting, pasting or duplicating a clip moves what comes after it on its track"
              : "Ripple off: other clips stay where they are"
          }
          pressed={!!project.ripple}
          className="ripple"
          onClick={actions.toggleRipple}
        >
          Ripple
        </TextToggle>
      </div>

      <MasterMeter />

      <div className="bar-actions">
        <IconButton
          label={project.canUndo ? `Undo ${project.undoName} (${key("undo")})` : "Nothing to undo"}
          disabled={!project.canUndo}
          className="in-menu"
          onClick={actions.undo}
        >
          <path d="M6 4L3 7l3 3M3 7h6.5a3.5 3.5 0 010 7H7" />
        </IconButton>
        <IconButton
          label={project.canRedo ? `Redo ${project.redoName} (${key("redo")})` : "Nothing to redo"}
          disabled={!project.canRedo}
          className="in-menu"
          onClick={actions.redo}
        >
          <path d="M10 4l3 3-3 3M13 7H6.5a3.5 3.5 0 000 7H9" />
        </IconButton>
        <button type="button" className="text-button collapses-late" aria-pressed={mixerOpen} onClick={actions.toggleMixer} title="Mixer (X)">
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 2v12M8 2v12M12 2v12M2.5 10h3M6.5 5h3M10.5 8h3" />
          </svg>
          <span className="bar-label">Mixer</span>
        </button>
        <button type="button" className="text-button collapses-late" aria-pressed={assistantOpen} onClick={onToggleAssistant} title="Assistant: ask your AI to compose, arrange and mix">
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M2.5 3.5h11v7.5H7l-3 2.5V11H2.5zM5.5 6.5h5M5.5 8.5h3" />
          </svg>
          <span className="bar-label">Assistant</span>
        </button>
        <button type="button" className="text-button collapses in-menu" onClick={actions.importAudio} title={`Import audio, MIDI, or a UTAU / OpenUtau song (UST, USTX) (${key("importAudio")})`}>
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M8 2v8M5 7l3 3 3-3M2.5 11v2.5h11V11" />
          </svg>
          <span className="bar-label">Import</span>
        </button>
        <button type="button" className="text-button collapses" onClick={actions.save} title={`Save (${key("save")})`}>
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M3 2.5h8l2.5 2.5v8.5h-11v-11zM5 2.5v3.5h5V2.5M5 13.5V9.5h6v4" />
          </svg>
          <span className="bar-label">Save</span>
        </button>
      </div>
    </header>
  );
}

function IconButton(props: {
  label: string;
  onClick: () => void;
  children: React.ReactNode;
  pressed?: boolean;
  disabled?: boolean;
  className?: string;
}) {
  return (
    <button
      type="button"
      className={`icon-button ${props.className ?? ""}`}
      aria-label={props.label}
      title={props.label}
      aria-pressed={props.pressed}
      disabled={props.disabled}
      onClick={props.onClick}
    >
      <svg viewBox="0 0 16 16" aria-hidden="true">
        {props.children}
      </svg>
    </button>
  );
}

/** An on/off switch that says what it is; the tooltip says what it does now. */
function TextToggle(props: { label: string; onClick: () => void; children: React.ReactNode; pressed: boolean; className: string }) {
  return (
    <button
      type="button"
      className={`text-toggle toggle-button ${props.className}`}
      title={props.label}
      aria-pressed={props.pressed}
      onClick={props.onClick}
    >
      {props.children}
    </button>
  );
}

/** Bars.beats.sixteenths and clock time, written straight to the DOM each frame while playing. */
function Position({ grid }: { grid: Grid }) {
  const barsRef = useRef<HTMLSpanElement>(null);
  const clockRef = useRef<HTMLSpanElement>(null);
  const gridRef = useRef(grid);
  gridRef.current = grid;

  useEffect(() => {
    let frame = 0;
    const paint = () => {
      const t = transport.positionNow();
      barsRef.current!.textContent = formatBars(t, gridRef.current);
      clockRef.current!.textContent = formatClock(t);
    };
    const loop = () => {
      paint();
      frame = transport.get().playing ? requestAnimationFrame(loop) : 0;
    };
    paint();
    const off = transport.subscribe((t) => {
      if (t.playing && !frame) frame = requestAnimationFrame(loop);
      if (!t.playing) paint();
    });
    return () => {
      off();
      cancelAnimationFrame(frame);
    };
  }, []);

  useEffect(() => {
    barsRef.current!.textContent = formatBars(transport.positionNow(), grid);
  }, [grid.bpm, grid.tempos, grid.timeSignature[0], grid.timeSignature[1]]);

  return (
    <div className="position" aria-label="Playhead position">
      <span className="position-bars" ref={barsRef} />
      <span className="position-clock" ref={clockRef} />
    </div>
  );
}

/** Which of the tempo map's segments the playhead is in: followed each frame while playing, but
    only a change of segment re-renders. */
function useSegmentAtPlayhead(grid: Grid): number {
  const segments = tempoSegments(grid);
  const find = () => {
    const t = transport.positionNow();
    let i = 0;
    while (i + 1 < segments.length && segments[i + 1].time <= t + 1e-9) i++;
    return i;
  };
  const findRef = useRef(find);
  findRef.current = find;
  const [index, setIndex] = useState(find);

  useEffect(() => {
    let frame = 0;
    const check = () => setIndex(findRef.current());
    const loop = () => {
      check();
      frame = transport.get().playing ? requestAnimationFrame(loop) : 0;
    };
    const off = transport.subscribe((t) => {
      if (t.playing && !frame) frame = requestAnimationFrame(loop);
      if (!t.playing) check();
    });
    return () => {
      off();
      cancelAnimationFrame(frame);
    };
  }, []);

  // A new tempo map: the playhead may be in another segment now.
  useEffect(() => setIndex(findRef.current()), [grid.tempos]);
  return Math.min(index, segments.length - 1);
}

/** The tempo at the playhead: editing it changes that part of the song (the first tempo before
    any change). */
function Tempo({ grid }: { grid: Grid }) {
  const index = useSegmentAtPlayhead(grid);
  const segments = tempoSegments(grid);
  const bpm = segments[index].bpm;
  const [draft, setDraft] = useState<string | null>(null);
  const shown = draft ?? (Math.round(bpm * 100) / 100).toString();
  const set = (value: number) => send({ type: "tempo.set", bpm: value, index });

  const commit = () => {
    if (draft === null) return;
    const value = Number(draft);
    setDraft(null);
    if (Number.isFinite(value) && value >= 20 && value <= 999 && value !== bpm) set(value);
  };

  const which = segments.length > 1 ? (index === 0 ? " · the song's first tempo" : ` · tempo change ${index} of ${segments.length - 1}`) : "";
  return (
    <label className="tempo" title={`Tempo at the playhead (20–999 BPM)${which}`} data-changes={segments.length > 1}>
      <input
        inputMode="decimal"
        value={shown}
        aria-label="Tempo in BPM"
        onChange={(e) => setDraft(e.target.value)}
        onBlur={commit}
        onKeyDown={(e) => {
          e.stopPropagation();
          if (e.key === "Enter") e.currentTarget.blur();
          if (e.key === "Escape") {
            setDraft(null);
            e.currentTarget.blur();
          }
          if (e.key === "ArrowUp" || e.key === "ArrowDown") {
            e.preventDefault();
            const next = Math.min(999, Math.max(20, Math.round(bpm) + (e.key === "ArrowUp" ? 1 : -1) * (e.shiftKey ? 10 : 1)));
            set(next);
          }
        }}
      />
      <span>BPM</span>
    </label>
  );
}
