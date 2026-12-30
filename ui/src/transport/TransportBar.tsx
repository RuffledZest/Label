import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { ProjectState } from "../bridge/protocol";
import { formatBars, formatClock, tempoPoints, tempoSegments, type Grid } from "../arrange/time";
import { Menu } from "../components/Menu";
import { stepText } from "../i18n/engineText";
import { t } from "../i18n/i18n";
import { useFit } from "../components/useFit";
import type { Actions } from "../state/actions";
import { keysFor, type CommandId, type KeyOverrides } from "../keys/keymap";
import { transport, useIsPlaying } from "../state/transport";
import { recentEntries } from "../state/recentSongs";
import { cancelTaps } from "../state/tapTempo";
import { useTappedBpm } from "../state/useTappedBpm";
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
  const [recentPaths, setRecentPaths] = useState<string[]>([]);
  const refreshRecent = () =>
    void send({ type: "project.recent" }).then((r) => {
      if (r.ok) setRecentPaths(r.songs);
    });
  // Ready before the menu first opens; opening it asks again (one that was moved has left the list).
  useEffect(() => {
    refreshRecent();
  }, [project.path, project.song]);
  // A tapped tempo is for this song as it is: not for the next one, nor after another tempo change.
  const tempoMap = JSON.stringify([project.song, project.bpm, project.tempos]);
  useEffect(() => () => cancelTaps(), [tempoMap]);
  const recent = recentEntries(recentPaths, project.path);
  useFit(bar, 4);
  const grid: Grid = { bpm: project.bpm, timeSignature: project.timeSignature, tempos: project.tempos, meters: project.timeSignatures };

  return (
    <header className="transport-bar" ref={bar}>
      {/* On the left, where the panel comes in. */}
      <IconButton label={t("Browser: files, instruments and effects ({key})", { key: key("toggleBrowser") })} pressed={browserOpen} className="toggle-button browser-button" onClick={actions.toggleBrowser}>
        <path d="M2.5 3.5h11v9h-11zM6.5 3.5v9" />
      </IconButton>
      {/* A menu that opens takes the focus: what it lists is looked up again then. */}
      <nav className="menus" aria-label={t("Menus")} onFocus={(e) => !(e.relatedTarget as Element | null)?.closest(".menu-list") && refreshRecent()}>
        <Menu
          label={t("File")}
          items={[
            { label: t("New Song"), shortcut: key("newSong"), onSelect: actions.newSong },
            { label: t("New from Template…"), onSelect: actions.newFromTemplate },
            { label: t("Open Song…"), shortcut: key("open"), onSelect: actions.open },
            { label: t("Open Song from ZIP…"), onSelect: actions.openZip },
            ...(recent.length
              ? [
                  { separator: true as const },
                  ...recent.map((song) => ({ label: song.label, onSelect: () => actions.openRecent(song.path) })),
                ]
              : []),
            { separator: true },
            { label: t("Save"), shortcut: key("save"), onSelect: actions.save },
            { label: t("Save As…"), shortcut: key("saveAs"), onSelect: actions.saveAs },
            { label: t("Save New Version"), shortcut: key("saveVersion"), onSelect: actions.saveVersion },
            { label: t("Earlier Versions…"), onSelect: actions.versions },
            { label: t("Remove Unused Audio…"), onSelect: actions.unusedAudio },
            { label: t("Save as Template…"), onSelect: actions.saveAsTemplate },
            { separator: true },
            { label: t("Import…"), shortcut: key("importAudio"), onSelect: actions.importAudio },
            { label: t("Export…"), shortcut: key("exportSong"), onSelect: actions.exportSong },
            { label: t("Export Song as ZIP…"), onSelect: actions.exportZip },
            { label: t("Export MIDI…"), onSelect: actions.exportMidi },
            { label: t("Export DAWproject…"), onSelect: actions.exportDawProject },
            { label: t("Song Notes…"), onSelect: actions.songNotes },
            { label: t("Song Credits…"), onSelect: actions.credits },
            { separator: true },
            { label: t("Settings…"), shortcut: key("audioSettings"), onSelect: actions.audioSettings },
            { label: t("Plugins…"), onSelect: actions.plugins },
          ]}
        />
        <Menu
          label={t("Edit")}
          items={[
            { label: project.canUndo ? t("Undo {name}", { name: stepText(project.undoName) }) : t("Undo"), shortcut: key("undo"), disabled: !project.canUndo, onSelect: actions.undo },
            { label: project.canRedo ? t("Redo {name}", { name: stepText(project.redoName) }) : t("Redo"), shortcut: key("redo"), disabled: !project.canRedo, onSelect: actions.redo },
            { label: t("Undo History…"), shortcut: key("history"), onSelect: actions.history },
            { separator: true },
            { label: t("Cut"), shortcut: key("cut"), disabled: !hasSelection, onSelect: actions.cut },
            { label: t("Copy"), shortcut: key("copy"), disabled: !hasSelection, onSelect: actions.copy },
            { label: t("Paste"), shortcut: key("paste"), disabled: !project.canPaste, onSelect: actions.paste },
            { label: t("Duplicate"), shortcut: key("duplicate"), disabled: !hasSelection, onSelect: actions.duplicate },
            { separator: true },
            { label: t("Repeat or Stop Repeating"), shortcut: key("repeatClips"), disabled: !hasSelection, onSelect: () => void actions.repeatClips() },
            { label: t("Split at Playhead"), shortcut: key("split"), onSelect: actions.split },
            { label: t("Join Clips"), shortcut: key("joinClips"), disabled: !hasSelection, onSelect: () => void actions.joinClips() },
            { label: t("Mute or Unmute Clips"), shortcut: key("muteClips"), disabled: !hasSelection, onSelect: actions.muteClips },
            { label: t("Delete"), shortcut: key("deleteClip"), disabled: !hasSelection, onSelect: actions.deleteClip },
            { separator: true },
            { label: t("Select All Clips"), shortcut: key("selectAll"), onSelect: actions.selectAll },
            { label: t("What's Causing This?…"), onSelect: actions.whatCauses },
            { separator: true },
            { label: t("Musical Typing"), shortcut: key("musicalTyping"), onSelect: actions.musicalTyping },
            { label: t("Capture MIDI"), shortcut: key("captureMidi"), onSelect: actions.captureMidi },
            { label: t("MIDI Panic (All Notes Off)"), onSelect: actions.midiPanic },
          ]}
        />
        <Menu
          label={t("Help")}
          buttonClassName="menu-button help-button"
          buttonContent={<span className="bar-label">{t("Help")}</span>}
          items={[
            { label: t("User Guide"), onSelect: actions.guide },
            { label: t("Find a Command…"), shortcut: key("findCommand"), onSelect: actions.findCommand },
            { label: t("Keyboard Shortcuts…"), shortcut: key("shortcuts"), onSelect: actions.shortcuts },
            { separator: true },
            { label: t("Report a Problem…"), onSelect: actions.reportProblem },
            { label: t("Join the Discord"), onSelect: actions.joinDiscord },
            { label: t("About Label"), onSelect: actions.about },
          ]}
        />
      </nav>

      <div className="song">
        <span className="song-name" title={project.path ?? t("Not saved yet")}>
          {project.name}
        </span>
        {project.dirty && <span className="song-edited">{t("Edited")}</span>}
      </div>

      <div className="transport-controls" role="group" aria-label={t("Transport")}>
        <IconButton label={t("Go to start ({key})", { key: "Home" })} onClick={actions.goToStart}>
          <path d="M3 3v10M13 3L6 8l7 5z" />
        </IconButton>
        <IconButton
          label={t(playing ? "Stop ({key})" : "Play ({key})", { key: key("togglePlay") })}
          pressed={playing}
          className="play-button"
          onClick={actions.togglePlay}
        >
          {playing ? <rect x="4" y="4" width="8" height="8" rx="1" /> : <path d="M5 3l8 5-8 5z" />}
        </IconButton>
        <IconButton
          label={project.recording ? t("Stop recording ({key} or {other})", { key: key("record"), other: key("togglePlay") }) : t("Record into armed tracks ({key})", { key: key("record") })}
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
                ? t("Looping the range on the ruler; recording records a take per pass ({key})", { key: key("toggleLoop") })
                : t("Looping: plays back to the start at the song's end ({key})", { key: key("toggleLoop") })
              : t("Loop off: stops at the song's end ({key})", { key: key("toggleLoop") })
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
        <Tempo grid={grid} onTap={actions.tapTempo} tapKey={key("tapTempo")} />
        <Menu
          label={t("Time signature")}
          buttonClassName="time-signature"
          buttonContent={`${project.timeSignature[0]}/${project.timeSignature[1]}`}
          items={timeSignatures.map(([n, d]) => ({
            label: `${n}/${d}`,
            checked: n === project.timeSignature[0] && d === project.timeSignature[1],
            onSelect: () => send({ type: "timeSignature.set", numerator: n, denominator: d }),
          }))}
        />
        <IconButton
          label={t(project.metronome ? "Metronome on ({key})" : "Metronome off ({key})", { key: key("toggleMetronome") })}
          pressed={project.metronome}
          className="toggle-button"
          onClick={actions.toggleMetronome}
        >
          <path d="M6.5 2h3l2.5 12H4zM8 10.5l4.5-6.5M5.5 10.5h5" />
        </IconButton>
        {/* Words, not icons: no icon says "count-in" or "punch" at a glance. */}
        <TextToggle
          label={t(project.countIn ? "Count-in on: a bar of clicks before recording" : "Count-in off: recording starts right away")}
          pressed={project.countIn}
          className="count-in"
          onClick={actions.toggleCountIn}
        >
          {t("Count-in")}
        </TextToggle>
        <TextToggle
          label={
            project.punch
              ? project.range
                ? project.loop
                  ? t("Punch on, but looping records the range pass by pass (turn looping off to punch)")
                  : t("Punch on: recording happens only inside the range")
                : t("Punch on: drag on the ruler's top strip to set the range to record in")
              : t("Punch off: recording starts where you press record")
          }
          pressed={project.punch}
          className="punch"
          onClick={actions.togglePunch}
        >
          {t("Punch")}
        </TextToggle>
        <TextToggle
          label={
            project.ripple
              ? t("Ripple on: moving, trimming, deleting, pasting or duplicating a clip moves what comes after it on its track")
              : t("Ripple off: other clips stay where they are")
          }
          pressed={!!project.ripple}
          className="ripple"
          onClick={actions.toggleRipple}
        >
          {t("Ripple")}
        </TextToggle>
      </div>

      <MasterMeter />

      <div className="bar-actions">
        <IconButton
          label={project.canUndo ? t("Undo {name} ({key})", { name: stepText(project.undoName), key: key("undo") }) : t("Nothing to undo")}
          disabled={!project.canUndo}
          className="in-menu"
          onClick={actions.undo}
        >
          <path d="M6 4L3 7l3 3M3 7h6.5a3.5 3.5 0 010 7H7" />
        </IconButton>
        <IconButton
          label={project.canRedo ? t("Redo {name} ({key})", { name: stepText(project.redoName), key: key("redo") }) : t("Nothing to redo")}
          disabled={!project.canRedo}
          className="in-menu"
          onClick={actions.redo}
        >
          <path d="M10 4l3 3-3 3M13 7H6.5a3.5 3.5 0 000 7H9" />
        </IconButton>
        <button type="button" className="text-button collapses-late" aria-pressed={mixerOpen} onClick={actions.toggleMixer} title={t("Mixer ({key})", { key: key("toggleMixer") })}>
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 2v12M8 2v12M12 2v12M2.5 10h3M6.5 5h3M10.5 8h3" />
          </svg>
          <span className="bar-label">{t("Mixer")}</span>
        </button>
        <button type="button" className="text-button collapses-late" aria-pressed={assistantOpen} onClick={onToggleAssistant} title={t("Assistant: ask your AI to compose, arrange and mix")}>
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M2.5 3.5h11v7.5H7l-3 2.5V11H2.5zM5.5 6.5h5M5.5 8.5h3" />
          </svg>
          <span className="bar-label">{t("Assistant")}</span>
        </button>
        <button type="button" className="text-button collapses in-menu" onClick={actions.importAudio} title={t("Import audio, MIDI, or a song from UTAU, OpenUtau or another DAW (UST, USTX, DAWproject) ({key})", { key: key("importAudio") })}>
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M8 2v8M5 7l3 3 3-3M2.5 11v2.5h11V11" />
          </svg>
          <span className="bar-label">{t("Import")}</span>
        </button>
        <button type="button" className="text-button collapses" onClick={actions.save} title={t("Save ({key})", { key: key("save") })}>
          <svg className="bar-icon" viewBox="0 0 16 16" aria-hidden="true">
            <path d="M3 2.5h8l2.5 2.5v8.5h-11v-11zM5 2.5v3.5h5V2.5M5 13.5V9.5h6v4" />
          </svg>
          <span className="bar-label">{t("Save")}</span>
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
    // The digits change some 30 times a second: nobody reads more, and each change is a layout.
    let painted = 0;
    const loop = (now: number) => {
      if (now - painted >= 30) {
        painted = now;
        paint();
      }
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
    <div className="position" aria-label={t("Playhead position")}>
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
function Tempo({ grid, onTap, tapKey }: { grid: Grid; onTap: () => void; tapKey: string }) {
  const index = useSegmentAtPlayhead(grid);
  const segment = tempoSegments(grid)[index];
  const points = tempoPoints(grid);
  const at = Math.max(0, points.findIndex((p) => p.change === segment.change));
  // While the tempo glides the box follows it; what is edited is the tempo the glide starts from.
  const bpm = points[at].bpm;
  const [draft, setDraft] = useState<string | null>(null);
  const tapped = useTappedBpm();
  const shown = draft ?? (tapped ?? Math.round(segment.bpm * (points[at].ramp ? 10 : 100)) / (points[at].ramp ? 10 : 100)).toString();
  const set = (value: number) => send({ type: "tempo.set", bpm: value, index: at });

  const commit = () => {
    if (draft === null) return;
    const value = Number(draft);
    setDraft(null);
    if (Number.isFinite(value) && value >= 20 && value <= 999 && value !== bpm) set(value);
  };

  const which = points.length > 1 ? (at === 0 ? " · the song's first tempo" : ` · tempo change ${at} of ${points.length - 1}`) : "";
  return (
    <div className="tempo" title={`Tempo at the playhead (20–999 BPM)${which}`} data-changes={points.length > 1}>
      <input
        inputMode="decimal"
        value={shown}
        aria-label={t("Tempo in BPM")}
        onChange={(e) => setDraft(e.target.value)}
        onFocus={() => points[at].ramp && setDraft((Math.round(bpm * 100) / 100).toString())}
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
            if (draft !== null) setDraft(String(next));
            set(next);
          }
        }}
      />
      {/* "Tap" while pointed at. Not focusable: T does the same from the keyboard, and a click
          mustn't take the focus (Space would tap instead of playing). */}
      <button
        type="button"
        className="tempo-tap"
        tabIndex={-1}
        title={t("Tap here in time with the music to set the tempo ({key})", { key: tapKey })}
        aria-label={t("Tap tempo")}
        data-tap={t("Tap")}
        data-tapping={tapped !== null}
        onPointerDown={(e) => {
          e.preventDefault();
          if (e.button !== 0) return;
          setDraft(null); // a number typed and not entered gives way
          onTap();
        }}
      >
        <span>BPM</span>
      </button>
    </div>
  );
}
