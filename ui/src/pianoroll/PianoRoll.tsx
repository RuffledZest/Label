import { forgetPressedTrack, pressedTrack } from "../arrange/deleteTrack";
import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { flushSync } from "react-dom";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { CurveName, DiffSingerVoice, KnownVoice, MidiClipState, Note, ProjectState, TrackState, UtauVoice } from "../bridge/protocol";
import { toFlat, toPoints, type Point } from "../vocal/curves";
import { tempoMap } from "../vocal/tempo";
import { beatAt, clipBeats, tempoSegments, type Grid, type MeterChange, type TempoChange } from "../arrange/time";
import { LANES, ParamLane, type LaneParam } from "../vocal/ParamLane";
import { SoundLane } from "../vocal/SoundLane";
import { withoutSoundEdits } from "../vocal/sounds";
import { VocalInspector } from "../vocal/VocalInspector";
import { KEYBOARD, kitRows, kitShift } from "./kitRows";
import { fitDrums, rowHeights } from "./rowHeight";
import { VocalLayer } from "../vocal/VocalLayer";
import { HelpButton } from "../help/HelpButton";
import { LyricSheet, lyricSheetOpen, rememberLyricSheet } from "../vocal/LyricSheet";
import { missingNotes, onShowMissing } from "../vocal/findMissing";
import { ClipVoiceMenu, clipVoiceItems } from "../vocal/ClipVoiceMenu";
import { useKnownVoices } from "../vocal/knownVoices";
import { songVoices } from "../vocal/voices";
import type { LyricLine } from "../vocal/lyricLines";
import { SilentPhrases } from "../vocal/SilentPhrases";
import { useVocalView } from "../vocal/view";
import { transport } from "../state/transport";
import { EditorPlayhead } from "./EditorPlayhead";
import { chordOf, keysFor, resolveInNotes, type CommandId } from "../keys/keymap";
import { currentKeyOverrides } from "../keys/useKeyBindings";
import { actOnKey, noteKey } from "../keys/keyLog";
import { keyWords } from "../keys/keyWords";
import { barEndAfter, barStartAt, editorBars } from "./bars";
import { ControllerLane } from "./ControllerLane";
import { laneInfo, MAIN_LANES, MORE_CCS, toEvents, toFlat as eventsToFlat, type ControllerEvent, type ControllerKey } from "./controllers";
import { openContextMenu } from "../components/ContextMenu";
import { Menu, type MenuItem } from "../components/Menu";
import { useFit } from "../components/useFit";
import { MoreMenu } from "../components/MoreMenu";
import { copyNotes, duplicateNotes, joinNotes, pasteNotes, pastePosition, quantizeNotes, splitNotes, type Edited, type NoteClip } from "./noteEdits";
import { chordName } from "./chordNames";
import { CHORDS, chop, chordPitches, humanize, legato, makeChords, reverse, strum, type Chord } from "./noteTools";
import { cellAt, cellOf, cellStart, changeLoudness, clearSteps, fillRow, fillSteps, hitsIn, repeatSteps, shiftRow, STEP_SIZES, stepBeats, type StepSize } from "./steps";
import { ghostNotes, ghostPath } from "./ghosts";
import { hasKey, stepInKey, stepsOfDrag } from "./songKey";
import { inScale, nearestInScale, scaleOfKey } from "../pitch/pitch";
import { KeyPicker } from "../pitch/KeyPicker";
import { editorPass } from "../arrange/repeats";
import { shiftLyrics } from "../vocal/shiftLyrics";
import { addBreaths } from "../vocal/breaths";
import "./pianoroll.css";
import "../vocal/vocal.css";


/** " (Q)": a piano-roll command's first key now, for a tooltip; nothing when it has none. */
const keyHint = (id: CommandId) => {
  const key = keysFor(id, currentKeyOverrides())[0];
  return key ? ` (${key})` : "";
};

type Props = {
  project: ProjectState;
  clipId: string;
  onClose: () => void;
  onNotice: (message: string) => void;
  /** The editor fills the window (the arrangement hides) until toggled back. */
  expanded: boolean;
  onToggleExpanded: () => void;
  /** Open another clip in the editor (the Lyric sheet chose a line there). */
  onOpenClip?: (clipId: string) => void;
};

/** What the editor needs of a track. */
export type EditorTrack = Pick<TrackState, "id" | "kind" | "name" | "colour" | "vocal"> & Partial<Pick<TrackState, "plugins">>;

/** Where the editor is. In Label (no host) it edits a clip on a track. In the Label Vocal plugin
    (ui/src/plugin) it edits the plugin's one part: from the song's start, with no clip end, on
    the host's tempo map (flat [beat, bpm, ...]); the host owns the playhead, so the ruler doesn't
    seek, and the window is the editor, so there is nothing to close or expand. */
export type EditorHost = { kind: "plugin"; tempo: number[] };

export type PartEditorProps = {
  track: EditorTrack;
  clip: MidiClipState;
  bpm: number;
  timeSignature: [number, number];
  /** In Label: the song's tempo map (ProjectState.tempos). */
  tempos?: TempoChange[];
  /** In Label: the song's time-signature changes (ProjectState.timeSignatures), for its bar lines. */
  meters?: MeterChange[];
  onClose: () => void;
  onNotice: (message: string) => void;
  expanded?: boolean;
  onToggleExpanded?: () => void;
  host?: EditorHost;
  /** The track's clips, for the Lyric sheet's lines across them (without: this clip only). */
  songClips?: MidiClipState[];
  onOpenClip?: (clipId: string) => void;
  /** A clip that repeats, as its first whole pass: takes a time in any repeat to that pass. */
  toPass?: (seconds: number) => number;
  /** The song's key, and its tracks for their notes behind this clip's (without: neither, as in the plugin). */
  songKey?: ProjectState["key"];
  songTracks?: TrackState[];
  /** The voices the song sings with, for the clip's voice menu (without: no menu, as in the plugin). */
  voices?: (UtauVoice | DiffSingerVoice)[];
  /** The voices chosen before on this computer, offered there too. */
  knownVoices?: KnownVoice[];
};

const KEYS_WIDTH = 64;     // keyboard column
const DRUMS_WIDTH = 104;   // …with drum names
const RULER_HEIGHT = 22;
const VELOCITY_HEIGHT = 64;
const EDGE = 6;            // px grab zone for resizing a note
const MIN_LENGTH = 1 / 16; // beats
const NAMES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
const isBlack = (pitch: number) => [1, 3, 6, 8, 10].includes(pitch % 12);
const ROWS = Array.from({ length: 128 }, (_, p) => p);
const noteName = (pitch: number) => `${NAMES[pitch % 12]}${Math.floor(pitch / 12) - 1}`;

type Drag =
  | { kind: "move" | "resize"; x0: number; y0: number; origin: Note[]; indices: number[]; started: boolean; auditioned: number; created?: boolean }
  | { kind: "velocity"; index: number; laneTop: number }
  /** The step grid: filling or emptying a drum's steps, or a hit's loudness. A press on a hit is
      none of them (null) until it moves: let go, it takes the hit out. */
  | { kind: "steps"; does: "fill" | "clear" | "loudness" | null; x0: number; y0: number; origin: Note[]; pitch: number; cell: number; hits: number[] }
  /** (On the step grid it starts anywhere: `hits` are those pressed, chosen or not by a plain click.)
      Ctrl/Shift-drag on empty space: a box that selects the notes it touches. `base`: what stays
      selected with them, `before`: what was when it began (a Ctrl/Shift-click on a hit adds to that). */
  | { kind: "box"; beat0: number; pitch0: number; base: Set<number>; before: Set<number>; hits?: number[]; moved?: boolean };

type Box = { beat0: number; pitch0: number; beat1: number; pitch1: number };

/** Finest musical step whose grid lines are at least 10 px apart. */
function gridStep(pxPerBeat: number) {
  for (const step of [1 / 8, 1 / 4, 1 / 2, 1]) if (step * pxPerBeat >= 10) return step;
  return 4;
}

/** A step in beats as musicians name it: 1/4 beat is "1/16". */
const gridName = (step: number) => (step >= 4 ? t("1 bar") : `1/${Math.round(4 / step)}`);

const EPSILON = 1e-6;

/** A drum track's tool and step size, kept while Label runs (the editor remounts per clip). */
let stepsChoice = { on: true, size: STEP_SIZES.find((s) => s.name === "1/16" && !s.triplet)! };
const sizeName = (size: StepSize) => (size.triplet ? t("{size} triplet", { size: size.name }) : size.name);

/** The lane under an instrument clip's notes, kept while Label runs (the editor remounts per clip). */
let instrumentLaneChoice: "velocity" | ControllerKey = "velocity";

/** Notes copied in any clip's editor (Ctrl+C / Ctrl+X), with where they were. */
let noteClipboard: { clip: NoteClip; clipId: string; end: number } | null = null;
/** Quantize's strength and swing (0..1), kept while Label runs: the defaults snap fully, straight. */
let quantizeChoice = { strength: 1, swing: 0 };
/** Whether notes stay in the song's key, and other clips' notes show: kept while Label runs. */
let keepInKeyChoice = false;
let othersChoice = false;
/** The chord a click writes (null: one note), kept while Label runs. */
let chordChoice: string | null = null;

const STRENGTHS = [1, 0.75, 0.5, 0.25];
const SWINGS = [0, 0.25, 0.5, 0.75, 1];
const percent = (x: number) => `${Math.round(x * 100)}%`;

export function PianoRoll(props: Props) {
  const { project, clipId, onClose, onNotice } = props;
  const found = useMemo(() => {
    for (const track of project.tracks)
      for (const clip of track.clips) if (clip.id === clipId && clip.kind === "midi") return { track, clip };
    return null;
  }, [project, clipId]);
  const voices = useMemo(() => songVoices(project.tracks), [project.tracks]);
  const knownVoices = useKnownVoices(voices.map((v) => v.path).join("\n"));
  // One that repeats: its notes are one pass, edited where it first plays whole.
  const pass = useMemo(
    () => (found?.clip.loop ? editorPass(found.clip, { bpm: project.bpm, timeSignature: project.timeSignature, tempos: project.tempos, meters: project.timeSignatures }) : null),
    [found, project.bpm, project.timeSignature, project.tempos, project.timeSignatures],
  );

  // The clip was deleted (or undone away): nothing to edit. A clip made a moment ago may not be in
  // the project state yet (the command's reply comes before the state), so a clip never seen gets
  // a short wait before the editor gives up on it.
  const seen = useRef<string | null>(null); // the clip id last found
  useEffect(() => {
    if (found) {
      seen.current = clipId;
      return;
    }
    if (seen.current === clipId) return onClose();
    const timer = window.setTimeout(onClose, 2000);
    return () => window.clearTimeout(timer);
  }, [found, clipId, onClose]);

  if (!found) return null;
  return <PartEditor key={clipId} track={found.track} clip={pass?.clip ?? found.clip} toPass={pass?.toPass} bpm={project.bpm} timeSignature={project.timeSignature} tempos={project.tempos}
    meters={project.timeSignatures}
    onClose={onClose} onNotice={onNotice} expanded={props.expanded} onToggleExpanded={props.onToggleExpanded}
    songClips={found.track.clips.filter((c): c is MidiClipState => c.kind === "midi")} onOpenClip={props.onOpenClip}
    voices={voices} knownVoices={knownVoices} songKey={project.key} songTracks={project.tracks} />;
}

/** The note editor (the Vocal Editor on vocal tracks) for one clip or part. */
export function PartEditor({ track, clip, bpm, timeSignature, tempos, meters, onClose, onNotice, expanded = false, onToggleExpanded, host, songClips, onOpenClip, voices, knownVoices = [], songKey, songTracks, toPass }: PartEditorProps) {
  const plugin = host?.kind === "plugin";
  const scroller = useRef<HTMLDivElement>(null);
  const [notes, setNotes] = useState<Note[]>(clip.notes);
  const [selected, setSelected] = useState<Set<number>>(new Set());
  const [pxPerBeat, setPxPerBeat] = useState(64);
  const zoomAnchor = useRef<{ beat: number; screenX: number } | null>(null);
  const rowAnchor = useRef<{ rows: number; screenY: number } | null>(null);
  const drag = useRef<Drag | null>(null);
  // A drum kit's rows are its pads, by name.
  const pads = track.plugins?.[0]?.pads ?? null;
  const padName = (pitch: number) => pads?.find((p) => p.note === pitch)?.name;
  const nameOf = (pitch: number) => padName(pitch) ?? noteName(pitch);
  const keysWidth = pads ? DRUMS_WIDTH : KEYS_WIDTH;
  /** The rows shown (kitRows.ts): the song's notes, not those being dragged, so they don't move meanwhile. */
  const [lowest, highest] = pads ? kitRows(pads, clip.notes) : KEYBOARD;
  const rows = ROWS.slice(lowest, highest + 1);
  const topOf = (pitch: number) => (highest - pitch) * row;
  // Its clips open on the step grid: click a drum's step on or off.
  const [stepping, setSteppingState] = useState(stepsChoice);
  const setStepping = (change: Partial<typeof stepsChoice>) => {
    stepsChoice = { ...stepsChoice, ...change };
    setSteppingState(stepsChoice);
  };
  const steps = !!pads && stepping.on;
  const lastLength = useRef(pads ? 0.25 : 1);
  const [box, setBox] = useState<Box | null>(null);
  /** The clip end while its handle is dragged, in beats. */
  const [endPreview, setEndPreview] = useState<number | null>(null);
  // Vocal clips: notes carry lyrics, typed into a note (double-click) or as a whole line.
  const vocal = track.kind === "vocal";
  const rowKind = pads ? "drums" : vocal ? "vocal" : "notes";
  const [row, setRow] = useState(() => rowHeights.get(rowKind));
  const [editingLyric, setEditingLyric] = useState<number | null>(null);
  const bar = useRef<HTMLElement>(null);
  const fit = useFit(bar, 4);
  const [lyricsOpen, setLyricsOpen] = useState(false);
  const [sheetOpen, setSheetOpen] = useState(lyricSheetOpen);
  const toggleSheet = (value: boolean) => {
    rememberLyricSheet(value);
    setSheetOpen(value);
  };

  // The plugin's beats are quarter notes on its host's tempo map (as it heard it). A clip in Label
  // has the song's beats (the time signature's note) on the song's tempo map (arrange/time.ts).
  const tempoKey = host?.tempo.join(",") ?? "";
  // eslint-disable-next-line react-hooks/exhaustive-deps
  const tempo = useMemo(() => (host ? tempoMap(host.tempo) : null), [tempoKey]);
  const song: Grid = useMemo(
    () =>
      tempo && host
        ? // The host's map as a grid in quarter notes (for the Lyric sheet's lines).
          { bpm: tempo.bpmAt(0), timeSignature: [timeSignature[0], 4], tempos: pairsOf(host.tempo) }
        : { bpm, timeSignature, tempos, meters },
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [tempo, bpm, timeSignature[0], timeSignature[1], tempos, meters],
  );
  const inClip = useMemo(() => clipBeats(song, clip), [song, clip.start, clip.offset]);
  /** Seconds per beat where the clip starts (for lengths shown in seconds: lead-ins, the inspector). */
  const secondsPerBeat = tempo ? 60 / tempo.bpmAt(0) : tempoSegments(song).find((_, i, all) => i + 1 >= all.length || all[i + 1].time > clip.start)!.secondsPerBeat;
  const beatsPerBar = plugin ? timeSignature[0] * (4 / timeSignature[1]) : timeSignature[0];
  /** The song beat at the clip's beat 0 (its content start). Bars are the song's (pianoroll/bars.ts):
      a clip can start partway through a bar, and the time signature can change along the song.
      The plugin's part starts at the host's beat 0, in bars of one length. */
  const firstBeat = plugin ? 0 : beatAt(song, clip.start - clip.offset);
  // The clip plays the notes between these beats (offset trims its start). The plugin's part has
  // no end: it reaches its last note, and the grid always offers a few empty bars after it.
  const regionStart = plugin ? 0 : inClip.startBeat;
  const savedEnd = plugin ? Math.max(0, ...clip.notes.map((n) => n.start + n.length)) : inClip.toBeat(clip.length);
  const regionEnd = endPreview ?? savedEnd;
  const contentBeats = Math.max(regionEnd, ...notes.map((n) => n.start + n.length), plugin ? beatsPerBar * 12 : 0) + beatsPerBar * 4;
  const step = steps ? stepBeats(stepping.size, timeSignature[1]) : gridStep(pxPerBeat);
  const stepName = steps ? sizeName(stepping.size) : gridName(step);

  /** The steps, on the song's beats wherever the clip starts. */
  const grid = useMemo(() => ({ step, origin: firstBeat }), [step, firstBeat]);
  // ---- The song's key, and what the other clips play -------------------------
  const scale = scaleOfKey(pads ? null : songKey);
  const [keepInKey, setKeepInKeyState] = useState(keepInKeyChoice);
  const inKey = keepInKey && hasKey(scale);
  const setKeepInKey = (value: boolean) => {
    keepInKeyChoice = value;
    setKeepInKeyState(value);
  };
  // Whole chords from one click (not for a drum kit or a voice). Those in the key need one.
  const [chordId, setChordIdState] = useState(chordChoice);
  const setChordId = (id: string | null) => {
    chordChoice = id;
    setChordIdState(id);
  };
  const chords = pads || vocal ? [] : CHORDS.filter((c) => !("inKey" in c) || hasKey(scale));
  const chord = chords.find((c) => c.id === chordId) ?? null;
  const [othersShown, setOthersShownState] = useState(othersChoice);
  const setOthersShown = (value: boolean) => {
    othersChoice = value;
    setOthersShownState(value);
  };
  const ghosts = useMemo(
    () => (othersShown && songTracks && !pads ? ghostNotes(songTracks, clip.id, song, firstBeat, 0, contentBeats) : []),
    [othersShown, songTracks, !pads, clip.id, song, firstBeat, contentBeats],
  );

  /** Where a note is drawn, in beats. The step grid shows a hit in its step, all of it, however short
      its note is or how early or late it was played: what is seen there is what a click takes. */
  const placeOf = (n: Note) => (steps ? { start: cellStart(cellOf(n.start, grid), grid), length: step } : n);

  // A new song state replaces the local copy, unless a gesture is in progress.
  useEffect(() => {
    if (drag.current) return;
    setNotes(clip.notes);
    // An undo or another edit can leave fewer notes: drop selected indices that no longer exist.
    setSelected((s) => ([...s].some((i) => i >= clip.notes.length) ? new Set([...s].filter((i) => i < clip.notes.length)) : s));
  }, [clip.notes]);

  // A drum kit opens on its pads: all of them where there's room, else the kick's end. Its rows get the
  // height that fits first (set below), and are drawn, to be there to scroll to.
  const toKick = () => {
    const el = scroller.current!;
    if (pads) el.scrollTop = RULER_HEIGHT + topOf(pads[0].note - 1) - el.clientHeight;
  };
  const kitOpening = useRef(false);
  useLayoutEffect(() => {
    if (kitOpening.current) toKick();
    kitOpening.current = false;
  }, [row]);

  // Open scrolled to the notes (or middle C), with the clip's start in view.
  useLayoutEffect(() => {
    const el = scroller.current!;
    const pitches = clip.notes.map((n) => n.pitch);
    const centre = pitches.length ? (Math.min(...pitches) + Math.max(...pitches)) / 2 : 60;
    el.scrollTop = topOf(centre) - el.clientHeight / 2;
    if (pads) {
      const fits = fitDrums(el.clientHeight - RULER_HEIGHT, pads.length);
      setRow(fits);
      kitOpening.current = fits !== row;
      if (fits === row) toKick();
    }
    el.scrollLeft = Math.max(0, regionStart * pxPerBeat - 24);
    // Only when opening this clip.
  }, []);

  // A row above the drums came or went (its last note moved to a drum): the drums stay where they are.
  const shownHighest = useRef(highest);
  useLayoutEffect(() => {
    scroller.current!.scrollTop += (highest - shownHighest.current) * row;
    shownHighest.current = highest;
  }, [highest]);

  // When the editor grows or shrinks (expanding it, resizing the window), keep the same pitches
  // in the middle of the view, rather than pinning the top edge and pushing the notes out of sight.
  useEffect(() => {
    const el = scroller.current!;
    let height = el.clientHeight;
    const observer = new ResizeObserver(() => {
      el.scrollTop += (height - el.clientHeight) / 2;
      height = el.clientHeight;
    });
    observer.observe(el);
    return () => observer.disconnect();
  }, []);

  // ---- Vocal Editor ---------------------------------------------------------
  /** "pitch": the grid draws the pitch line instead of notes. */
  const [tool, setTool] = useState<"notes" | "pitch">("notes");
  const [chosenLane, setLane] = useState<LaneParam | "velocity" | "sounds">(vocal ? "volume" : "velocity");
  // Instrument clips: velocity or a controller lane (a CC, pitch bend).
  const [instrumentLane, setInstrumentLaneState] = useState<"velocity" | ControllerKey>(instrumentLaneChoice);
  const setInstrumentLane = (next: "velocity" | ControllerKey) => {
    instrumentLaneChoice = next;
    setInstrumentLaneState(next);
  };
  const [otherCc, setOtherCc] = useState<string | null>(null); // the "CC number" field, while open
  const controllerInfo = !vocal && instrumentLane !== "velocity" ? laneInfo(instrumentLane) : null;
  const lanesWithData = Object.keys(clip.controllers ?? {}).filter((k) => (clip.controllers?.[k]?.length ?? 0) > 0 && laneInfo(k));
  // Tabs: velocity, the main lanes, then any other lane this clip has or the user picked.
  const extraLanes = [...new Set([...lanesWithData, ...(controllerInfo ? [controllerInfo.key] : [])])].filter(
    (k) => !MAIN_LANES.some((l) => l.key === k),
  ) as ControllerKey[];
  const commitControllers = async (key: ControllerKey, events: ControllerEvent[], action: string) => {
    const reply = await send({ type: "clip.setControllers", id: clip.id, lane: key, points: eventsToFlat(events), action });
    if (!reply.ok) onNotice(reply.error);
  };
  // The voice this clip sings with: its own, else the track's. A DiffSinger voice reacts only to
  // some lanes (e.g. no Tension or Breath): the rest are hidden.
  const voice = clip.voice ?? track.vocal?.voice;
  const sung = useMemo(
    () => (clip.voice && track.vocal ? { ...track, vocal: { ...track.vocal, voice: clip.voice } } : track),
    [clip.voice, track],
  );
  const usable = (name: LaneParam | "sounds") =>
    name === "sounds" ? !!voice : voice?.kind !== "diffsinger" || voice.lanes === null || voice.lanes.includes(name);
  const lane: LaneParam | "velocity" | "sounds" = chosenLane === "velocity" || usable(chosenLane) ? chosenLane : "volume";
  const view = useVocalView(vocal ? track.vocal?.view : undefined);
  // The grid's x axis is the clip's content beats; the rendered view is in timeline seconds.
  const toBeat = useCallback(
    (seconds: number) => (tempo ? tempo.beatAt(seconds) : inClip.toBeat(seconds - clip.start)),
    [tempo, clip.start, inClip],
  );
  const toSeconds = useCallback(
    (beat: number) => (tempo ? tempo.secondsAt(beat) : clip.start + inClip.toSeconds(beat)),
    [tempo, clip.start, inClip],
  );
  // Parsed once per song state, so a lane's drawn stroke stays until the curve really changes.
  const curves = useMemo(() => {
    const names: CurveName[] = ["pitch", "volume", "gender", "tension", "breath"];
    return Object.fromEntries(names.map((n) => [n, toPoints(clip.curves?.[n])])) as Record<CurveName, Point[]>;
  }, [clip.curves]);
  const curve = (name: CurveName) => curves[name];
  // Clicking or dragging in the ruler moves the playhead (snapped to the grid; Alt for free),
  // so you can listen from any note without going back to the arrangement.
  const seekTo = (e: React.PointerEvent) => {
    const { beat } = pointToNote(e);
    const seconds = Math.max(0, toSeconds(e.altKey ? beat : Math.round(beat / step) * step));
    transport.setLocal({ position: seconds });
    send({ type: "transport.seek", time: seconds });
  };
  const playheadX = useCallback((seconds: number) => keysWidth + toBeat(toPass?.(seconds) ?? seconds) * pxPerBeat, [toBeat, toPass, pxPerBeat, keysWidth]);

  const commitCurve = async (name: CurveName, points: Point[], action: string) => {
    const reply = await send({ type: "clip.setCurve", id: clip.id, param: name, points: toFlat(points), action });
    if (!reply.ok) onNotice(reply.error);
  };
  // Which sound each note starts; only while the notes on screen are the song's (indices match).
  const phonemes = vocal && notes === clip.notes ? track.vocal?.phonemes[clip.id] : undefined;
  // The Sounds lane keeps showing them while an edit of its own is on its way (a sound edit never
  // adds, removes or reorders notes, so the indices still match).
  const lanePhonemes = vocal && notes.length === clip.notes.length ? track.vocal?.phonemes[clip.id] : undefined;

  /** Feedback while placing and dragging notes: an instrument plays the note, a voice sings it. */
  const audition = (pitch: number, velocity = 100, lyric?: string) =>
    send({ type: "track.audition", id: track.id, pitch, velocity, durationMs: vocal ? 420 : 220, ...(vocal ? { lyric: lyric ?? "a", clipId: clip.id } : {}) });

  /** Notes in time order, as indices into `notes` (Tab moves through them). */
  const byTime = () => notes.map((_, i) => i).sort((a, b) => notes[a].start - notes[b].start || notes[a].pitch - notes[b].pitch);

  /** A lyric typed into one note. Several words ("sa ku ra") fill that note and the ones after it. */
  const commitLyric = async (index: number, text: string) => {
    const value = text.trim();
    if (!value || value === notes[index]?.lyric) return;
    if (/\s/.test(value)) {
      const order = byTime();
      const reply = await send({ type: "clip.setLyrics", id: clip.id, text: value, indices: order.slice(order.indexOf(index)) });
      if (!reply.ok) onNotice(reply.error);
      else if (reply.unused > 0) onNotice(t(reply.unused > 1 ? "{count} syllables left over: add more notes for them." : "1 syllable left over: add more notes for it.", { count: reply.unused }));
      return;
    }
    // A new lyric is sung automatically: sounds picked for the old one don't carry over.
    commit(notes.map((n, i) => (i === index ? { ...withoutSoundEdits(n), lyric: value } : n)), "Edit Lyric");
  };

  /** The Lyrics panel: a whole line onto the selected notes (or all of them), one syllable each. */
  const applyLyrics = async (text: string, create: boolean) => {
    const order = byTime();
    const indices = selected.size ? order.filter((i) => selected.has(i)) : order;
    const reply = await send({ type: "clip.setLyrics", id: clip.id, text, indices, create });
    if (!reply.ok) return onNotice(reply.error);
    setLyricsOpen(false);
    if (reply.created > 0) onNotice(t(reply.created > 1 ? "Added {count} notes for the extra syllables. Drag them into place." : "Added a note for the extra syllable. Drag it into place.", { count: reply.created }));
    else if (reply.unused > 0) onNotice(t(reply.unused > 1 ? "{count} syllables left over: add more notes for them." : "1 syllable left over: add more notes for it.", { count: reply.unused }));
  };

  /** The Lyric sheet chose a line in this clip: show and select its notes (and, clicked, play from it). */
  const jumpToLine = (line: LyricLine, clicked: boolean) => {
    const indices = line.notes.filter((n) => n.clipId === clip.id && n.index < notes.length).map((n) => n.index);
    if (!indices.length) return;
    showNotes(indices);
    if (clicked && !plugin) {
      transport.setLocal({ position: line.start });
      send({ type: "transport.seek", time: line.start });
    }
  };

  /** Selects notes and brings them into view. */
  const showNotes = (indices: number[]) => {
    setSelected(new Set(indices));
    const el = scroller.current!;
    const first = Math.min(...indices.map((i) => notes[i].start));
    const last = Math.max(...indices.map((i) => notes[i].start + notes[i].length));
    // Scroll only if the line isn't already in view, so moving through lines doesn't jolt the grid.
    const left = el.scrollLeft, right = left + el.clientWidth - keysWidth;
    if (first * pxPerBeat < left || last * pxPerBeat > right) el.scrollLeft = Math.max(0, first * pxPerBeat - 24);
    const pitches = indices.map((i) => notes[i].pitch);
    const top = topOf(Math.max(...pitches)), bottom = topOf(Math.min(...pitches) - 1);
    if (top < el.scrollTop || bottom > el.scrollTop + el.clientHeight - RULER_HEIGHT)
      el.scrollTop = topOf((Math.min(...pitches) + Math.max(...pitches)) / 2) - el.clientHeight / 2;
  };

  // "2 lyrics missing" was clicked: opening this clip, or with it open.
  const showMissingLyrics = useRef((_: readonly string[]) => {});
  showMissingLyrics.current = (missing) => {
    const indices = missingNotes(notes, missing);
    if (indices.length) showNotes(indices);
  };
  useLayoutEffect(() => onShowMissing(clip.id, (missing) => showMissingLyrics.current(missing)), [clip.id]);

  const commit = async (next: Note[], action: string) => {
    setNotes(next);
    // Notes drawn or moved past the clip's end make the clip longer (to the end of that bar),
    // in the same undo step. The clip never shrinks on its own.
    const lastEnd = Math.max(0, ...next.map((n) => n.start + n.length));
    const length =
      !plugin && lastEnd > savedEnd + EPSILON ? inClip.toSeconds(barEndAfter(song, firstBeat, lastEnd - EPSILON)) : undefined;
    const reply = await send({ type: "clip.setNotes", id: clip.id, notes: next, action, length });
    if (!reply.ok) {
      onNotice(reply.error);
      setNotes(clip.notes);
    }
  };

  const snapBeat = (beat: number, free: boolean) => (free ? Math.max(0, beat) : Math.max(0, Math.round(beat / step) * step));

  /** Q: moves starts and ends toward the grid (Quantize's strength and swing), for the selected
      notes (or all of them), and says what it did. */
  const [quantizeOptions, setQuantizeOptions] = useState(quantizeChoice);
  const chooseQuantize = (change: Partial<typeof quantizeChoice>) => {
    quantizeChoice = { ...quantizeChoice, ...change };
    setQuantizeOptions(quantizeChoice);
  };
  const quantize = () => {
    const targets = selected.size ? selected : new Set(notes.map((_, i) => i));
    if (!targets.size) return;
    // Swing follows the song's bars wherever the clip starts (the plugin's part starts on its beat 0).
    const origin = plugin ? 0 : beatAt(song, clip.start - clip.offset);
    // (The step grid is on the song's beats, so there it snaps to those.)
    const by = steps ? firstBeat : 0;
    const barStart = (beat: number) => (plugin ? Math.floor(beat / beatsPerBar + 1e-6) * beatsPerBar : barStartAt(song, origin - by, beat));
    const { notes: moved, changed } = quantizeNotes(by ? notes.map((n) => ({ ...n, start: n.start + by })) : notes, targets, { grid: step, ...quantizeOptions, barStart });
    const next = by ? moved.map((n) => ({ ...n, start: Math.max(0, n.start - by) })) : moved;
    if (!changed) return onNotice(t(selected.size ? "The selected notes are already on the {grid} grid. Zoom in for a finer grid." : "The notes are already on the {grid} grid. Zoom in for a finer grid.", { grid: stepName }));
    commit(next, "Quantize");
    const how = [quantizeOptions.strength < 1 ? t("{percent} strength", { percent: percent(quantizeOptions.strength) }) : "", quantizeOptions.swing > 0 ? t("{percent} swing", { percent: percent(quantizeOptions.swing) }) : ""]
      .filter(Boolean)
      .join(", ");
    onNotice(t(changed > 1 ? "Quantized {count} notes to {grid}{how}." : "Quantized 1 note to {grid}{how}.", { count: changed, grid: stepName, how: how && ` (${how})` }));
  };
  const quantizeMenu: MenuItem[] = [
    ...STRENGTHS.map((s) => ({ label: t("Strength {percent}", { percent: percent(s) }), checked: Math.abs(quantizeOptions.strength - s) < EPSILON, onSelect: () => chooseQuantize({ strength: s }) })),
    { separator: true },
    ...SWINGS.map((s) => ({ label: s ? t("Swing {percent}", { percent: percent(s) }) : t("No swing"), checked: Math.abs(quantizeOptions.swing - s) < EPSILON, onSelect: () => chooseQuantize({ swing: s }) })),
  ];

  // ---- Copy, paste, duplicate, split, join -----------------------------------
  /** The playhead in this clip's beats (none in the plugin: its host owns the playhead). */
  const playheadBeat = () => (plugin ? null : inClip.toBeat((toPass?.(transport.positionNow()) ?? transport.positionNow()) - clip.start));
  const apply = (edited: Edited, action: string) => {
    setSelected(new Set(edited.select));
    commit(edited.notes, action);
  };
  const copySelection = (sel: number[]) => {
    const picked = sel.filter((i) => notes[i]);
    const copied = copyNotes(notes, picked);
    if (!copied) return false;
    const first = Math.min(...picked.map((i) => notes[i].start));
    noteClipboard = { clip: copied, clipId: clip.id, end: first + copied.length };
    return true;
  };
  const paste = () => {
    if (!noteClipboard) return onNotice(t("Copy some notes first (select them, then Ctrl+C)."));
    const playhead = playheadBeat();
    const region = { start: regionStart, end: regionEnd };
    const after = noteClipboard.clipId === clip.id ? noteClipboard.end : null;
    const at = pastePosition(playhead, region, after);
    const n = noteClipboard.clip.notes.length;
    apply(pasteNotes(notes, noteClipboard.clip, at, vocal), n > 1 ? "Paste Notes" : "Paste Note");
    // Not at the playhead: the next paste follows this one, rather than landing on top of it.
    if (pastePosition(playhead, region, null) !== playhead || playhead === null)
      noteClipboard = { ...noteClipboard, clipId: clip.id, end: at + noteClipboard.clip.length };
  };
  const remove = (sel: number[], cut = false) => {
    if (cut && !copySelection(sel)) return;
    setSelected(new Set());
    const many = sel.length > 1;
    commit(notes.filter((_, i) => !sel.includes(i)), cut ? (many ? "Cut Notes" : "Cut Note") : many ? "Delete Notes" : "Delete Note");
  };
  const duplicate = (sel: number[]) => {
    const edited = steps ? repeatSteps(notes, sel, grid, beatsPerBar) : duplicateNotes(notes, sel, step, vocal);
    if (edited) apply(edited, sel.length > 1 ? "Duplicate Notes" : "Duplicate Note");
  };
  const split = (sel: number[]) => {
    const at = playheadBeat();
    const edited = at === null ? null : splitNotes(notes, sel, at, vocal);
    if (!edited) return onNotice(plugin ? t("Splitting notes needs Label's playhead: split them in Label.") : t("Put the playhead inside the selected notes to split them there."));
    apply(edited, "Split Notes");
  };
  const join = (sel: number[]) => {
    const edited = joinNotes(notes, sel);
    if (!edited) return onNotice(t("Select two or more notes of the same pitch to join them."));
    apply(edited, "Join Notes");
  };

  // ---- Right-click: what the selected notes can become, a drum's row --------
  const keyOf = (id: CommandId) => keysFor(id, currentKeyOverrides())[0];
  const noteMenu = (sel: number[]): MenuItem[] => {
    /** An item that does an edit, or can't be chosen when it would change nothing. */
    const edit = (label: string, edited: Edited | null, action: string): MenuItem => ({ label, disabled: !edited, onSelect: () => edited && apply(edited, action) });
    const made: Chord = chord ?? chords[0];
    return [
      { label: t("Cut"), shortcut: keyOf("notesCut"), onSelect: () => remove(sel, true) },
      { label: t("Copy"), shortcut: keyOf("notesCopy"), onSelect: () => void copySelection(sel) },
      { label: t("Duplicate"), shortcut: keyOf("notesDuplicate"), onSelect: () => duplicate(sel) },
      { label: t("Delete"), shortcut: keyOf("notesDelete"), onSelect: () => remove(sel) },
      ...(plugin && !vocal ? [] : [{ separator: true } as const]),
      ...(plugin ? [] : [{ label: t("Split at Playhead"), shortcut: keyOf("notesSplit"), onSelect: () => split(sel) }]),
      { label: t("Join Notes"), shortcut: keyOf("notesJoin"), disabled: !joinNotes(notes, sel), onSelect: () => join(sel) },
      ...(steps ? [] : [edit(t("Legato: Reach the Next Note"), legato(notes, sel), "Legato")]),
      // A voice sings one note at a time, and has its own timing and loudness.
      ...(vocal
        ? [
            { separator: true } as const,
            edit(t("Lyrics One Note Earlier"), shiftLyrics(notes, sel, -1), "Shift Lyrics"),
            edit(t("Lyrics One Note Later"), shiftLyrics(notes, sel, 1), "Shift Lyrics"),
            edit(sel.length > 1 ? t("Breathe Between Phrases") : t("Breathe Before This Note"), addBreaths(notes, sel, secondsPerBeat, regionStart), "Add Breath"),
          ]
        : [
            ...(steps ? [] : [edit(t("Chop to {grid}", { grid: stepName }), chop(notes, sel, step), "Chop Notes")]),
            edit(t("Reverse Order"), reverse(notes, sel), "Reverse Notes"),
            { separator: true } as const,
            ...(pads
              ? []
              : [
                  edit(t("Make Chords: {chord}", { chord: chordName(made.id) }), makeChords(notes, sel, made, scale), "Make Chords"),
                  edit(t("Strum Chords"), strum(notes, sel), "Strum"),
                ]),
            edit(t("Humanize"), humanize(notes, sel), "Humanize"),
            edit(t("Louder"), { notes: changeLoudness(notes, sel, 10), select: sel }, "Change Velocity"),
            edit(t("Quieter"), { notes: changeLoudness(notes, sel, -10), select: sel }, "Change Velocity"),
          ]),
    ];
  };
  const rowMenu = (pitch: number): MenuItem[] => {
    const change = (next: Note[], action: string) => {
      setSelected(new Set());
      commit(next, action);
    };
    const inRow = (n: Note) => n.pitch === pitch && n.start >= regionStart - EPSILON && n.start < regionEnd - EPSILON;
    const empty = !notes.some(inRow);
    const shift = (by: number) => change(shiftRow(notes, pitch, by, regionStart, regionEnd, grid), "Move Steps");
    return [
      ...[1, 2, 4, 8].map((every) => ({
        label: every === 1 ? t("Fill Every Step") : t("Fill Every {count} Steps", { count: every }),
        onSelect: () => change(fillRow(notes, pitch, every, regionStart, regionEnd, grid), "Fill Steps"),
      })),
      { separator: true },
      { label: t("Move One Step Earlier"), disabled: empty, onSelect: () => shift(-1) },
      { label: t("Move One Step Later"), disabled: empty, onSelect: () => shift(1) },
      { separator: true },
      { label: t("Clear {drum}", { drum: nameOf(pitch) }), disabled: empty, onSelect: () => change(notes.filter((n) => !inRow(n)), "Remove Steps") },
    ];
  };
  const onGridContextMenu = (e: React.MouseEvent<HTMLElement>) => {
    if (e.defaultPrevented) return; // the pitch pen's right-drag
    const { beat, pitch } = pointToNote(e);
    const over = steps ? hitsIn(notes, pitch, cellAt(beat, grid), grid) : notes.flatMap((n, i) => (n.pitch === pitch && beat >= n.start && beat < n.start + n.length ? [i] : [])).slice(-1);
    // On chosen hits: theirs. Elsewhere on a drum's row: the row's.
    if (steps && !over.some((i) => selected.has(i))) {
      if (padName(pitch) === undefined) return e.preventDefault();
      return openContextMenu(e, nameOf(pitch), rowMenu(pitch));
    }
    if (!over.length)
      return openContextMenu(e, t("Notes"), [
        { label: t("Paste"), shortcut: keyOf("notesPaste"), disabled: !noteClipboard, onSelect: paste },
        { label: t("Select All Notes"), shortcut: keyOf("notesSelectAll"), disabled: !notes.length, onSelect: () => setSelected(new Set(notes.map((_, i) => i))) },
      ]);
    const sel = over.some((i) => selected.has(i)) ? [...selected] : over;
    setSelected(new Set(sel));
    openContextMenu(e, t("Notes"), noteMenu(sel));
  };

  // ---- Clip length: drag the end marker in the ruler -------------------------
  const onEndDown = (e: React.PointerEvent) => {
    if (e.button !== 0) return;
    e.stopPropagation();
    e.currentTarget.setPointerCapture(e.pointerId);
    setEndPreview(savedEnd);
  };
  const endFrom = (e: React.PointerEvent) => {
    const { beat } = pointToNote(e);
    return Math.max(regionStart + (e.altKey ? MIN_LENGTH : step), snapBeat(beat, e.altKey));
  };
  const onEndMove = (e: React.PointerEvent) => {
    if (endPreview !== null) setEndPreview(endFrom(e));
  };
  const onEndUp = async (e: React.PointerEvent) => {
    if (endPreview === null) return;
    const end = endFrom(e);
    setEndPreview(null);
    if (Math.abs(end - savedEnd) < EPSILON) return;
    const reply = await send({
      type: "clip.trim",
      id: clip.id,
      start: clip.start,
      length: inClip.toSeconds(end),
      offset: clip.offset,
    });
    if (!reply.ok) onNotice(reply.error);
  };

  const boxFrom = (e: React.PointerEvent) => ({ base: new Set(e.shiftKey ? selected : []), before: selected });

  const pointToNote = (e: { clientX: number; clientY: number }) => {
    const rect = scroller.current!.getBoundingClientRect();
    const x = e.clientX - rect.left + scroller.current!.scrollLeft - keysWidth;
    const y = e.clientY - rect.top + scroller.current!.scrollTop - RULER_HEIGHT;
    return { beat: x / pxPerBeat, pitch: Math.max(lowest, Math.min(highest, highest - Math.floor(y / row))) };
  };

  // ---- Keyboard: handled before the arrange view's shortcuts --------------
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      // (The browser panel has its own keys, beside an open editor too.)
      if ((e.target as HTMLElement).closest("input, textarea, dialog, [role=menu], .browser")) return;
      // A focused sound in the Sounds lane has its own keys (arrows, Delete): only Escape is ours.
      if ((e.target as HTMLElement).closest(".pr-sounds") && e.key !== "Escape") return;
      const sel = [...selected];
      const handled = () => {
        forgetPressedTrack(); // a key about the notes: Delete is about them again, too
        e.preventDefault();
        e.stopPropagation();
      };

      if (e.key === "Escape") {
        handled();
        if (sel.length) setSelected(new Set());
        else if (!plugin) onClose();
        return;
      }

      // The piano roll's commands, on the user's keys (Settings → Shortcuts; keys/keymap.ts).
      const chord = chordOf(e);
      const command = chord ? resolveInNotes(chord, currentKeyOverrides()) : null;
      const act = (run: () => unknown) => void (command && chord && actOnKey(command, chord, keyWords(command, null, null), run));

      if (command === "notesSelectAll") {
        handled();
        act(() => setSelected(new Set(notes.map((_, i) => i))));
        return;
      }
      if (command === "notesQuantize") {
        handled();
        if (!e.repeat) act(quantize);
        return;
      }
      // Paste always pastes notes here (or says there are none), never a clip on the timeline.
      if (command === "notesPaste") {
        handled();
        if (!e.repeat) act(paste);
        return;
      }
      // Vocal Editor tools: notes, pitch pen.
      if (vocal && (command === "toolNotes" || command === "toolPitch")) {
        handled();
        if (!e.repeat) act(() => setTool(command === "toolPitch" ? "pitch" : "notes"));
        return;
      }
      // A track's header was pressed last: Delete is about the track (App.tsx asks).
      if (command === "notesDelete" && pressedTrack()) return;
      // While editing notes, keys that act on notes must never fall through to the arrangement and
      // delete, cut, split or duplicate the clip being edited.
      if (!sel.length) {
        if (command === "notesDelete" || command === "notesCopy" || command === "notesCut" || command === "notesDuplicate") {
          handled();
          if (!e.repeat && chord) noteKey(command, chord, t("No note is selected"));
        } else if (command === "notesSplit" || command === "notesJoin") {
          handled();
          if (!e.repeat) act(() => onNotice(command === "notesSplit" ? t("Select the notes to split first.") : t("Select the notes to join first.")));
        }
        return;
      }

      if (command === "notesDelete") {
        handled();
        act(() => remove(sel));
      } else if (command === "notesCopy") {
        handled();
        act(() => copySelection(sel));
      } else if (command === "notesCut") {
        handled();
        if (!e.repeat) act(() => remove(sel, true));
      } else if (command === "notesDuplicate") {
        handled();
        if (!e.repeat) act(() => duplicate(sel));
      } else if (command === "notesSplit") {
        handled();
        if (!e.repeat) act(() => split(sel));
      } else if (command === "notesJoin") {
        handled();
        if (!e.repeat) act(() => join(sel));
      } else if (e.key === "ArrowUp" || e.key === "ArrowDown") {
        handled();
        const by = (e.key === "ArrowUp" ? 1 : -1) * (e.shiftKey ? 12 : 1);
        // In a kit: to the next drum, or not at all (an octave up is no drum in particular).
        if (pads && kitShift(pads, sel.map((i) => notes[i].pitch), by) !== by) return;
        const moved = (pitch: number) => (inKey && !e.shiftKey ? stepInKey(scale, pitch, by) : Math.max(0, Math.min(127, pitch + by)));
        const next = notes.map((n, i) => (selected.has(i) ? { ...n, pitch: moved(n.pitch) } : n));
        audition(next[sel[0]].pitch, 100, next[sel[0]].lyric);
        commit(next, "Transpose");
      }
    };
    window.addEventListener("keydown", onKey, true);
    return () => window.removeEventListener("keydown", onKey, true);
  });

  // ---- Notes: create, select, move, resize ---------------------------------
  const noDrum = (pitch: number) => onNotice(t("The kit has no drum on {note}, so a note there would be silent. It wasn't added.", { note: noteName(pitch) }));
  const onGridPointerDown = (e: React.PointerEvent) => {
    if (e.button !== 0) return;
    const target = e.target as HTMLElement;
    const index = target.dataset.note !== undefined ? Number(target.dataset.note) : -1;
    e.currentTarget.setPointerCapture(e.pointerId);

    if (steps) {
      const { beat, pitch } = pointToNote(e);
      const cell = cellAt(beat, grid);
      const hits = hitsIn(notes, pitch, cell, grid);
      if (e.shiftKey || e.ctrlKey || e.metaKey) {
        drag.current = { kind: "box", beat0: beat, pitch0: pitch, ...boxFrom(e), hits };
        return;
      }
      // No drum on this row, or the piece of a step before the clip's start: nothing to add.
      if (!hits.length && padName(pitch) === undefined) return noDrum(pitch);
      if (!hits.length && cellStart(cell, grid) < 0) return;
      drag.current = { kind: "steps", does: hits.length ? null : "fill", x0: e.clientX, y0: e.clientY, origin: notes, pitch, cell, hits };
      if (hits.length) return;
      setSelected(new Set());
      setNotes(fillSteps(notes, pitch, cell, cell, grid));
      audition(pitch);
      return;
    }

    if (index < 0 && (e.shiftKey || e.ctrlKey || e.metaKey)) {
      // Ctrl on empty space: drag a box to select the notes in it. With Shift they are added.
      const { beat, pitch } = pointToNote(e);
      drag.current = { kind: "box", beat0: beat, pitch0: pitch, ...boxFrom(e) };
      setBox({ beat0: beat, pitch0: pitch, beat1: beat, pitch1: pitch });
      return;
    }

    if (index < 0) {
      // Empty space: add a note (last used length), then dragging right sets its length.
      const { beat, pitch: row } = pointToNote(e);
      if (pads && padName(row) === undefined) return noDrum(row);
      const pitch = inKey ? Math.max(0, Math.min(127, nearestInScale(scale, row))) : row;
      const start = e.altKey ? Math.max(0, beat) : Math.floor(beat / step) * step;
      const note: Note = { pitch, start, length: lastLength.current, velocity: 100, ...(vocal ? { lyric: "a" } : {}) };
      const pitches = chord ? chordPitches(chord, pitch, scale) : [pitch];
      const next = [...notes, ...pitches.map((p) => ({ ...note, pitch: p }))];
      const added = pitches.map((_, i) => notes.length + i);
      setNotes(next);
      setSelected(new Set(added));
      pitches.forEach((p) => audition(p));
      drag.current = { kind: "resize", x0: e.clientX, y0: e.clientY, origin: next, indices: added, started: true, auditioned: pitch, created: true };
      return;
    }

    let nextSelected = selected;
    if (e.shiftKey || e.ctrlKey || e.metaKey) {
      nextSelected = new Set(selected);
      if (nextSelected.has(index)) nextSelected.delete(index);
      else nextSelected.add(index);
    } else if (!selected.has(index)) {
      nextSelected = new Set([index]);
    }
    setSelected(nextSelected);

    const rect = target.getBoundingClientRect();
    const resize = e.clientX > rect.right - EDGE && rect.width > EDGE * 2;
    audition(notes[index].pitch, notes[index].velocity, notes[index].lyric);
    drag.current = {
      kind: resize ? "resize" : "move",
      x0: e.clientX,
      y0: e.clientY,
      origin: notes,
      indices: [...nextSelected],
      started: false,
      auditioned: notes[index].pitch,
    };
  };

  /** Notes as they would be if the gesture ended at this pointer position. */
  const applyDrag = (d: Extract<Drag, { kind: "move" | "resize" }>, e: { clientX: number; clientY: number; altKey: boolean }) => {
    const dBeats = (e.clientX - d.x0) / pxPerBeat;
    const free = e.altKey;

    if (d.kind === "move") {
      const rowsUp = -Math.round((e.clientY - d.y0) / row);
      const dPitch = pads ? kitShift(pads, d.indices.map((i) => d.origin[i].pitch), rowsUp) : rowsUp;
      const lead = d.origin[d.indices[0]];
      const shift = snapBeat(lead.start + dBeats, free) - lead.start;
      // Along the key, each by as many of its notes: a chord stays one of the key's.
      const keySteps = inKey ? stepsOfDrag(scale, lead.pitch, dPitch) : 0;
      const moved = (pitch: number) => (inKey ? stepInKey(scale, pitch, keySteps) : Math.max(0, Math.min(127, pitch + dPitch)));
      return d.origin.map((n, i) =>
        d.indices.includes(i)
          ? { ...n, start: Math.max(0, n.start + shift), pitch: moved(n.pitch) }
          : n,
      );
    }

    return d.origin.map((n, i) => {
      if (!d.indices.includes(i)) return n;
      const end = snapBeat(n.start + n.length + dBeats, free);
      return { ...n, length: Math.max(free ? MIN_LENGTH : step, end - n.start) };
    });
  };

  /** The notes as the step grid's gesture leaves them at this pointer position. */
  const applySteps = (d: Extract<Drag, { kind: "steps" }>, e: { clientX: number; clientY: number }) => {
    const to = cellAt(pointToNote(e).beat, grid);
    if (d.does === "fill") return fillSteps(d.origin, d.pitch, d.cell, to, grid);
    if (d.does === "loudness") return changeLoudness(d.origin, d.hits.some((i) => selected.has(i)) ? [...selected] : d.hits, d.y0 - e.clientY);
    return clearSteps(d.origin, d.pitch, d.cell, d.does === "clear" ? to : d.cell, grid);
  };

  const onGridPointerMove = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.kind === "steps") {
      const dx = Math.abs(e.clientX - d.x0), dy = Math.abs(e.clientY - d.y0);
      if (d.does === null) {
        if (Math.max(dx, dy) < 4) return;
        d.does = dy > dx ? "loudness" : "clear";
        if (d.does === "clear") setSelected(new Set());
      }
      setNotes(applySteps(d, e));
      return;
    }
    if (d?.kind === "box") {
      const { beat, pitch } = pointToNote(e);
      if (d.hits && !d.moved && pitch === d.pitch0 && Math.abs(beat - d.beat0) * pxPerBeat < 4) return;
      d.moved = true;
      const next = { beat0: d.beat0, pitch0: d.pitch0, beat1: beat, pitch1: pitch };
      setBox(next);
      const [from, to] = [Math.min(next.beat0, next.beat1), Math.max(next.beat0, next.beat1)];
      const [low, high] = [Math.min(next.pitch0, next.pitch1), Math.max(next.pitch0, next.pitch1)];
      const hit = new Set(d.base);
      notes.forEach((n, i) => {
        const { start, length } = placeOf(n);
        if (n.pitch >= low && n.pitch <= high && start < to && start + length > from) hit.add(i);
      });
      setSelected(hit);
      return;
    }
    if (!d || d.kind === "velocity") {
      const t = e.target as HTMLElement;
      if (steps) t.style.cursor = "";
      else if (t.dataset.note !== undefined) {
        const r = t.getBoundingClientRect();
        t.style.cursor = e.clientX > r.right - EDGE && r.width > EDGE * 2 ? "ew-resize" : "grab";
      }
      return;
    }
    if (!d.started && Math.hypot(e.clientX - d.x0, e.clientY - d.y0) < 3) return;
    d.started = true;

    const next = applyDrag(d, e);
    const leadPitch = next[d.indices[0]].pitch;
    if (d.kind === "move" && leadPitch !== d.auditioned) {
      d.auditioned = leadPitch;
      audition(leadPitch, 100, next[d.indices[0]].lyric);
    }
    setNotes(next);
  };

  // The final state comes from the release position itself, not the last render:
  // a quick release can arrive before React has drawn the last move.
  const onGridPointerUp = (e: React.PointerEvent) => {
    const d = drag.current;
    drag.current = null;
    if (d?.kind === "box") {
      if (d.hits?.length && !d.moved) {
        // Ctrl/Shift-click on a hit: in or out of the selection.
        const next = new Set(d.before), chosen = d.hits.every((i) => next.has(i));
        for (const i of d.hits) chosen ? next.delete(i) : next.add(i);
        setSelected(next);
      } else if (!d.moved) setSelected(d.base); // a click beside the notes
      return setBox(null);
    }
    if (d?.kind === "steps") {
      const next = applySteps(d, e);
      if (d.does === "loudness") return void commit(next, "Change Velocity");
      setSelected(new Set());
      const many = Math.abs(next.length - d.origin.length) > 1;
      return void commit(next, d.does === "fill" ? (many ? "Add Steps" : "Add Step") : many ? "Remove Steps" : "Remove Step");
    }
    if (!d || d.kind === "velocity") return;

    const final = d.started ? applyDrag(d, e) : d.origin;

    // The next new note gets the length of the last one drawn or resized.
    if (d.kind === "resize" && (d.created || d.indices.length === 1)) lastLength.current = final[d.indices[0]].length;

    if (d.created) commit(final, d.indices.length > 1 ? "Add Chord" : "Add Note");
    else if (d.started) commit(final, d.kind === "move" ? (d.indices.length > 1 ? "Move Notes" : "Move Note") : "Resize Note");
  };

  // ---- Velocity lane -------------------------------------------------------
  const velocityFrom = (clientY: number, laneTop: number) =>
    Math.max(1, Math.min(127, Math.round(127 * (1 - (clientY - laneTop - 4) / (VELOCITY_HEIGHT - 8)))));

  const velocityOrigin = useRef<Note[]>([]);

  const withVelocity = (base: Note[], index: number, clientY: number, laneTop: number) =>
    base.map((n, i) => (i === index ? { ...n, velocity: velocityFrom(clientY, laneTop) } : n));

  const onVelocityDown = (e: React.PointerEvent, index: number) => {
    e.stopPropagation();
    e.currentTarget.setPointerCapture(e.pointerId);
    const laneTop = (e.currentTarget.parentElement as HTMLElement).getBoundingClientRect().top;
    drag.current = { kind: "velocity", index, laneTop };
    velocityOrigin.current = notes;
    setNotes(withVelocity(notes, index, e.clientY, laneTop));
  };

  const onVelocityMove = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.kind !== "velocity") return;
    setNotes(withVelocity(velocityOrigin.current, d.index, e.clientY, d.laneTop));
  };

  const onVelocityUp = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.kind !== "velocity") return;
    drag.current = null;
    commit(withVelocity(velocityOrigin.current, d.index, e.clientY, d.laneTop), "Change Velocity");
  };

  // ---- Zoom ------------------------------------------------------------------
  useEffect(() => {
    const el = scroller.current!;
    // A mouse or touchpad sends several steps per frame; a sideways zoom adds them up and draws once.
    let frame = 0, delta = 0, clientX = 0;
    const apply = () => {
      // The beat under the pointer stays under it (over the keyboard: the first one in view).
      const screenX = Math.max(0, clientX - el.getBoundingClientRect().left - keysWidth);
      const factor = Math.exp(-delta * 0.0015);
      frame = delta = 0;
      flushSync(() =>
        setPxPerBeat((p) => {
          const next = Math.min(400, Math.max(12, p * factor));
          if (next !== p) zoomAnchor.current ??= { beat: (el.scrollLeft + screenX) / p, screenX };
          return next;
        }),
      );
    };
    const onWheel = (e: WheelEvent) => {
      if (!e.ctrlKey) return;
      e.preventDefault();
      if (e.shiftKey) {
        // Taller or lower rows; the note under the pointer stays under it.
        const screenY = Math.max(0, e.clientY - el.getBoundingClientRect().top - RULER_HEIGHT);
        const next = rowHeights.zoom(rowKind, e.deltaY || e.deltaX); // Shift turns the wheel sideways
        setRow((from) => {
          if (next !== from) rowAnchor.current ??= { rows: (el.scrollTop + screenY) / from, screenY };
          return next;
        });
        return;
      }
      delta += e.deltaY;
      clientX = e.clientX;
      if (!frame) frame = requestAnimationFrame(apply);
    };
    el.addEventListener("wheel", onWheel, { passive: false });
    return () => {
      el.removeEventListener("wheel", onWheel);
      cancelAnimationFrame(frame);
    };
  }, []);
  useLayoutEffect(() => {
    const anchor = zoomAnchor.current;
    zoomAnchor.current = null;
    if (!anchor) return;
    const el = scroller.current!;
    el.scrollLeft = Math.max(0, anchor.beat * pxPerBeat - anchor.screenX);
    // The lanes below follow the grid's scroll event, which the browser sends a frame later: tell
    // them now, or they are drawn once with the new zoom at the old place.
    el.dispatchEvent(new Event("scroll"));
  }, [pxPerBeat]);

  useLayoutEffect(() => {
    const anchor = rowAnchor.current;
    rowAnchor.current = null;
    if (anchor) scroller.current!.scrollTop = Math.max(0, anchor.rows * row - anchor.screenY);
  }, [row]);

  const width = contentBeats * pxPerBeat;
  const height = rows.length * row;
  const bars = plugin
    ? Array.from({ length: Math.ceil(contentBeats / beatsPerBar) }, (_, i) => ({ beat: i * beatsPerBar, bar: i + 1 }))
    : editorBars(song, firstBeat, contentBeats);
  // Number every bar, or every 2nd, 4th... when bars are narrow (short bars, zoomed out), so the
  // numbers never run into each other. Every bar keeps its line.
  const shortestBar = Math.min(...bars.slice(1).map((b, i) => b.beat - bars[i].beat), beatsPerBar);
  let numberEvery = 1;
  while (shortestBar * numberEvery * pxPerBeat < 28 && numberEvery < 64) numberEvery *= 2;

  const keepInKeyShown = !!songTracks && !pads && hasKey(scale);
  // What the bar has no room for, in the order it goes (pianoroll.css: .bar-late).
  const more: MenuItem[] = [
    ...(fit >= 2 && keepInKeyShown ? [{ label: t("Keep in key"), checked: keepInKey, onSelect: () => setKeepInKey(!keepInKey) }] : []),
    ...(fit >= 2 && songTracks && !pads ? [{ label: t("Other notes"), checked: othersShown, onSelect: () => setOthersShown(!othersShown) }] : []),
    ...(fit >= 3 && vocal ? [
      { label: t("Lyrics…"), onSelect: () => setLyricsOpen(true) },
      { label: t("Lyric sheet"), checked: sheetOpen, onSelect: () => toggleSheet(!sheetOpen) },
    ] : []),
    ...(fit >= 3 ? [
      { separator: true as const },
      { label: t("Quantize"), shortcut: keysFor("notesQuantize", currentKeyOverrides())[0], disabled: !notes.length, onSelect: quantize },
      ...quantizeMenu,
    ] : []),
    ...(fit >= 4 && vocal && voices ? [
      { separator: true as const },
      ...clipVoiceItems({ clip, trackVoice: track.vocal?.voice ?? null, voices, known: knownVoices, onNotice }),
    ] : []),
  ];

  return (
    <section className="piano-roll" aria-label={t("Piano roll: {clip} on {track}", { clip: clip.name, track: track.name })} style={{ "--track-colour": track.colour, "--keys-width": `${keysWidth}px`, "--row": `${row}px` } as React.CSSProperties}>
      <header className="piano-roll-bar" ref={bar}>
        {!plugin && (
          <>
            <span className="piano-roll-swatch" aria-hidden="true" />
            <span className="piano-roll-title">
              {clip.name}
              {/* New clips are named after their track: say the track only when it adds something. */}
              {clip.name !== track.name && <span> · {track.name}</span>}
            </span>
          </>
        )}
        {pads && (
          <div className="pr-tools" role="radiogroup" aria-label={t("Tool")}>
            <button type="button" role="radio" aria-checked={steps} onClick={() => setStepping({ on: true })} title={t("Steps: click a drum's steps on and off")}>
              <svg viewBox="0 0 16 16" aria-hidden="true">
                <rect x="1.5" y="5.5" width="3.5" height="5" rx="1" />
                <rect x="6.25" y="5.5" width="3.5" height="5" rx="1" opacity="0.4" />
                <rect x="11" y="5.5" width="3.5" height="5" rx="1" />
              </svg>
              <span className="pr-tool-name">{t("Steps")}</span>
            </button>
            <button type="button" role="radio" aria-checked={!steps} onClick={() => setStepping({ on: false })} title={t("Notes: add, move and resize notes")}>
              <svg viewBox="0 0 16 16" aria-hidden="true">
                <rect x="2" y="5" width="8" height="3.5" rx="1" />
                <rect x="7" y="9.5" width="7" height="3.5" rx="1" />
              </svg>
              <span className="pr-tool-name">{t("Notes")}</span>
            </button>
          </div>
        )}
        {vocal && (
          <div className="pr-tools" role="radiogroup" aria-label={t("Tool")}>
            <button type="button" role="radio" aria-checked={tool === "notes"} onClick={() => setTool("notes")} title={t("Notes: add, move and resize notes") + keyHint("toolNotes")}>
              <svg viewBox="0 0 16 16" aria-hidden="true">
                <rect x="2" y="5" width="8" height="3.5" rx="1" />
                <rect x="7" y="9.5" width="7" height="3.5" rx="1" />
              </svg>
              <span className="pr-tool-name">{t("Notes")}</span>
            </button>
            <button type="button" role="radio" aria-checked={tool === "pitch"} onClick={() => setTool("pitch")} title={t("Pitch pen: draw the pitch line") + keyHint("toolPitch")}>
              <svg viewBox="0 0 16 16" aria-hidden="true">
                <path d="M1.5 11c2-5 3.5-5 5-1.5S10 13 14.5 5" />
              </svg>
              <span className="pr-tool-name">{t("Pitch")}</span>
            </button>
          </div>
        )}
        <span className="piano-roll-hint">
          {vocal
            ? tool === "pitch"
              ? t("Drag to draw the pitch line · Alt-drag or right-drag to make it automatic again · N back to notes")
              : t("Double-click a note to type its lyric (Tab: next note) · Lyrics… for a whole line · click to add · drag to move · P pitch pen")
            : steps
              ? t("Click a step on or off · drag along a row for several · drag a hit up or down for its loudness · Ctrl-drag to select (Shift: add)")
            : t("Click to add · drag to move · edge to resize · Ctrl-drag to select (Shift: add) · ↑↓ transpose · Alt free · drag the ▸ in the ruler to lengthen the clip")}
        </span>
        {steps ? (
          <Menu label={t("Step size")} buttonClassName="text-button" buttonContent={<>{t("Step {size}", { size: stepName })}<span aria-hidden="true"> ▾</span></>}
            items={STEP_SIZES.map((size) => ({ label: sizeName(size), checked: size === stepping.size, onSelect: () => setStepping({ size }) }))} />
        ) : (
          <span className="piano-roll-grid" title={t("Snap grid (zoom with Ctrl+scroll to change it)")}>{t("Grid {grid}", { grid: stepName })}</span>
        )}
        {chords.length > 0 && (
          <Menu label={t("What a click writes: one note, or a whole chord")} buttonClassName="text-button"
            buttonContent={<>{chord ? chordName(chord.id) : t("Chord")}<span aria-hidden="true"> ▾</span></>}
            items={[
              { label: t("One note"), checked: !chord, onSelect: () => setChordId(null) },
              { separator: true },
              ...chords.map((c) => ({ label: chordName(c.id), checked: c === chord, onSelect: () => setChordId(c.id) })),
            ]} />
        )}
        {songTracks && !pads && (
          <>
            <KeyPicker scale={scale} keyTitle={t("The song's key")} scaleTitle={t("The song's scale: rows outside it are dark")} onNotice={onNotice} />
            {hasKey(scale) && (
              <button type="button" className="text-button bar-late" aria-pressed={keepInKey} onClick={() => setKeepInKey(!keepInKey)}
                title={t("New notes land in the key, and moving notes takes them along it")}>
                {t("Keep in key")}
              </button>
            )}
            <button type="button" className="text-button bar-late" aria-pressed={othersShown} onClick={() => setOthersShown(!othersShown)}
              title={t("Show the notes other clips play at the same time, behind this one's")}>
              {t("Other notes")}
            </button>
          </>
        )}
        {vocal && voices && (
          <ClipVoiceMenu clip={clip} trackVoice={track.vocal?.voice ?? null} voices={voices} known={knownVoices} onNotice={onNotice} />
        )}
        {vocal && (
          <button type="button" className="text-button bar-later" aria-expanded={lyricsOpen} onClick={() => setLyricsOpen((o) => !o)}
            title={t("Type a lyric line: one syllable per note")}>
            {t("Lyrics…")}
          </button>
        )}
        {vocal && (
          <button type="button" className="text-button bar-later" aria-pressed={sheetOpen} onClick={() => toggleSheet(!sheetOpen)}
            title={t("The song's words, one line per phrase: edit a line to change its notes")}>
            {t("Lyric sheet")}
          </button>
        )}
        <button
          type="button"
          className="text-button bar-later"
          disabled={!notes.length}
          onClick={quantize}
          title={(selected.size ? t("Snap the selected notes to the grid") : t("Snap all notes to the grid")) + keyHint("notesQuantize")}
        >
          {t("Quantize")}
        </button>
        <Menu label={t("Quantize strength and swing")} items={quantizeMenu} buttonClassName="text-button pr-quantize-options"
          buttonContent={<span aria-hidden="true">▾</span>} />
        <MoreMenu items={more} />
        <HelpButton topic={vocal ? "vocal" : steps ? "steps" : "notes"} />
        {!plugin && (<>
        <button
          type="button"
          className="icon-button"
          aria-pressed={expanded}
          aria-label={expanded ? t("Show the arrangement again") : t("Expand the editor to the whole window")}
          title={expanded ? t("Restore (show the arrangement)") : t("Expand to the whole window")}
          onClick={onToggleExpanded}
        >
          <svg viewBox="0 0 16 16" aria-hidden="true">
            {expanded ? <path d="M6 2v4H2M10 14v-4h4M6 6L2 2M10 10l4 4" /> : <path d="M2 6V2h4M14 10v4h-4M2 2l4 4M14 14l-4-4" />}
          </svg>
        </button>
        <button type="button" className="icon-button" aria-label={t("Close piano roll (Esc)")} title={t("Close (Esc)")} onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
        </>)}
      </header>

      {vocal && lyricsOpen && (
        <LyricsPanel selectedCount={selected.size} noteCount={notes.length} language={track.vocal?.language ?? "ja"} onApply={applyLyrics} onClose={() => setLyricsOpen(false)} />
      )}

      <div className="pr-body">
      <div className="pr-main">
      <div ref={scroller} className="piano-roll-scroll">
        <div className="piano-roll-canvas" style={{ width: keysWidth + width, height: RULER_HEIGHT + height }}>
          {/* Ruler */}
          <div
            className="pr-ruler"
            style={{ marginLeft: keysWidth, width }}
            title={plugin ? undefined : t("Click to move the playhead here")}
            onPointerDown={(e) => {
              // In a plugin the host owns the playhead: plugins have no way to move it.
              if (e.button !== 0 || plugin) return;
              e.currentTarget.setPointerCapture(e.pointerId);
              seekTo(e);
            }}
            onPointerMove={(e) => {
              if (e.currentTarget.hasPointerCapture(e.pointerId)) seekTo(e);
            }}
          >
            {bars.filter((b) => (b.bar - 1) % numberEvery === 0).map((b) => (
              <span key={b.bar} style={{ transform: `translateX(${b.beat * pxPerBeat}px)` }}>
                {b.bar}
              </span>
            ))}
            {!plugin && !toPass && <div
              className="pr-clip-end"
              role="slider"
              aria-label={t("Clip end")}
              aria-valuenow={Math.round(regionEnd * 100) / 100}
              data-dragging={endPreview !== null}
              style={{ transform: `translateX(${regionEnd * pxPerBeat}px)` }}
              title={t("Drag to make the clip longer or shorter")}
              onPointerDown={onEndDown}
              onPointerMove={onEndMove}
              onPointerUp={onEndUp}
              onPointerCancel={() => setEndPreview(null)}
            />}
          </div>
          <div className="pr-corner" />
          <EditorPlayhead xOf={playheadX} height={RULER_HEIGHT + height} scroller={scroller} insetLeft={keysWidth} />

          {/* Keyboard */}
          <div className="pr-keys" data-drums={!!pads} style={{ height }}>
            {[...rows].reverse().map((pitch) => (
              <button
                key={pitch}
                type="button"
                tabIndex={-1}
                className="pr-key"
                data-black={isBlack(pitch)}
                data-pad={padName(pitch) !== undefined || undefined}
                style={{ top: topOf(pitch) }}
                onPointerDown={(e) => e.button === 0 && audition(pitch)}
                onContextMenu={(e) => (steps && padName(pitch) !== undefined ? openContextMenu(e, nameOf(pitch), rowMenu(pitch)) : e.preventDefault())}
                aria-label={nameOf(pitch)}
                title={!pads ? undefined : padName(pitch) ? `${nameOf(pitch)} (${noteName(pitch)})` : t("{note}: no drum", { note: noteName(pitch) })}
              >
                {padName(pitch) ?? (pads || pitch % 12 === 0 ? noteName(pitch) : "")}
              </button>
            ))}
          </div>

          {/* Grid + notes */}
          <div
            className="pr-grid"
            data-steps={steps || undefined}
            style={
              {
                left: keysWidth,
                top: RULER_HEIGHT,
                width,
                height,
                "--beat": `${pxPerBeat}px`,
                // Zoomed far out, a line per step would be a grey wash.
                "--step": `${pxPerBeat * (step * pxPerBeat >= 4 ? step : gridStep(pxPerBeat))}px`,
                "--grid-from": `${-firstBeat * pxPerBeat}px`,
              } as React.CSSProperties
            }
            onPointerDown={onGridPointerDown}
            onContextMenu={onGridContextMenu}
            onPointerMove={onGridPointerMove}
            onPointerUp={onGridPointerUp}
            onDoubleClick={(e) => {
              // By position, not event target: the press captured the pointer to the grid.
              if (!vocal) return;
              const { beat, pitch } = pointToNote(e);
              const index = notes.findIndex((n) => n.pitch === pitch && beat >= n.start && beat < n.start + n.length);
              if (index >= 0) setEditingLyric(index);
            }}
            onPointerCancel={() => {
              drag.current = null;
              setNotes(clip.notes);
            }}
          >
            {/* With a key, the rows outside it are the dark ones, and its root's are tinted. In a kit's clip,
                those without a drum are. */}
            {rows.filter((p) => (pads ? padName(p) === undefined : hasKey(scale) ? !inScale(scale, p) : isBlack(p))).map((pitch) => (
              <div key={pitch} className="pr-black-row" data-no-drum={!!pads || undefined} style={{ top: topOf(pitch) }} />
            ))}
            {hasKey(scale) && rows.filter((p) => p % 12 === scale.root).map((pitch) => <div key={pitch} className="pr-root-row" style={{ top: topOf(pitch) }} />)}
            {bars.map((b) => (
              <div key={b.bar} className="pr-bar-line" style={{ transform: `translateX(${b.beat * pxPerBeat}px)` }} />
            ))}
            <div className="pr-outside" style={{ width: regionStart * pxPerBeat }} />
            {!plugin && <div className="pr-outside" style={{ left: regionEnd * pxPerBeat, right: 0 }} />}
            {!plugin && <div className="pr-end-line" style={{ transform: `translateX(${regionEnd * pxPerBeat}px)` }} />}
            {vocal && track.vocal && (
              <SilentPhrases silent={track.vocal.silent} from={toSeconds(regionStart)} to={toSeconds(regionEnd)} toX={(s) => toBeat(s) * pxPerBeat} />
            )}
            {ghosts.length > 0 && (
              <svg className="pr-ghosts" width={width} height={height} aria-hidden="true">
                {ghosts.map((g) => <path key={g.colour} d={ghostPath(g.notes, pxPerBeat, row)} fill={g.colour} />)}
              </svg>
            )}
            {box && (
              <div
                className="pr-box"
                style={{
                  left: Math.min(box.beat0, box.beat1) * pxPerBeat,
                  width: Math.abs(box.beat1 - box.beat0) * pxPerBeat,
                  top: topOf(Math.max(box.pitch0, box.pitch1)),
                  height: (Math.abs(box.pitch1 - box.pitch0) + 1) * row,
                }}
              />
            )}
            {vocal && (
              <VocalLayer
                part="under"
                view={view}
                toBeat={toBeat}
                toSeconds={toSeconds}
                pxPerBeat={pxPerBeat}
                row={row}
                width={width}
                height={height}
                scroller={scroller}
                insetLeft={keysWidth}
                insetTop={RULER_HEIGHT}
                colour={track.colour}
                tool={tool}
                pitch={curve("pitch")}
                onCommitPitch={(points, action) => commitCurve("pitch", points, action)}
              />
            )}
            {notes.map((n, i) => {
              const place = placeOf(n);
              return (
              <div
                key={i}
                data-note={i}
                className="pr-note"
                data-selected={selected.has(i)}
                data-no-drum={(pads && padName(n.pitch) === undefined) || undefined}
                style={{
                  transform: `translate(${place.start * pxPerBeat}px, ${topOf(n.pitch)}px)`,
                  width: Math.max(3, place.length * pxPerBeat - 1),
                  opacity: 0.45 + 0.55 * (n.velocity / 127),
                }}
                title={pads && padName(n.pitch) === undefined ? t("{note}: the kit has no drum here, so this note is silent. Drag it to a drum, or delete it.", { note: noteName(n.pitch) }) : vocal ? t("{lyric} · {note} · double-click to edit the lyric", { lyric: n.lyric ?? "", note: noteName(n.pitch) }) : t("{note} · velocity {velocity}", { note: nameOf(n.pitch), velocity: n.velocity })}
              >
                {phonemes?.[i] && (
                  // The sound this note starts: its consonant begins `lead` seconds before the note.
                  <span
                    className="pr-phoneme"
                    data-missing={phonemes[i]!.alias === ""}
                    data-same={phonemes[i]!.alias === n.lyric || undefined}
                    style={{ "--lead": `${(phonemes[i]!.lead / secondsPerBeat) * pxPerBeat}px` } as React.CSSProperties}
                  >
                    {phonemes[i]!.alias || "?"}
                  </span>
                )}
              </div>
              );
            })}
            {vocal && (
              <VocalLayer
                part="over"
                view={view}
                toBeat={toBeat}
                toSeconds={toSeconds}
                pxPerBeat={pxPerBeat}
                row={row}
                width={width}
                height={height}
                scroller={scroller}
                insetLeft={keysWidth}
                insetTop={RULER_HEIGHT}
                colour={track.colour}
                tool={tool}
                pitch={curve("pitch")}
                onCommitPitch={(points, action) => commitCurve("pitch", points, action)}
              />
            )}
            {vocal && notes.map((n, i) => (
              // Over the pitch line, which would otherwise run through the words.
              <span key={i} className="pr-lyric" data-selected={selected.has(i)} data-back={tool === "pitch" || undefined}
                style={{ transform: `translate(${n.start * pxPerBeat}px, ${topOf(n.pitch)}px)`, maxWidth: Math.max(3, n.length * pxPerBeat - 1), "--loud": `${45 + 55 * (n.velocity / 127)}%` } as React.CSSProperties}>
                {n.lyric}
              </span>
            ))}
            {vocal && editingLyric !== null && notes[editingLyric] && (
              <LyricField
                key={editingLyric}
                note={notes[editingLyric]}
                pxPerBeat={pxPerBeat}
                row={row}
                onDone={(text, move) => {
                  const index = editingLyric;
                  if (text !== null) commitLyric(index, text);
                  if (move === 0 || text === null) return setEditingLyric(null);
                  const order = byTime();
                  const next = order[order.indexOf(index) + move];
                  setEditingLyric(next ?? null);
                  if (next !== undefined) setSelected(new Set([next]));
                }}
              />
            )}
          </div>
        </div>
      </div>

      {/* Lanes under the grid, scrolled with it: velocity, and on vocal tracks the expression curves */}
      {vocal && (
        <div className="pr-lane-tabs" role="tablist" aria-label={t("Lane")}>
          {(["sounds", "volume", "gender", "tension", "breath", "velocity"] as const).filter((name) => name === "velocity" || usable(name)).map((name) => (
            <button key={name} type="button" role="tab" aria-selected={lane === name} onClick={() => setLane(name)}>
              {name === "velocity" ? t("Velocity") : name === "sounds" ? t("Sounds") : t(LANES[name].name)}
            </button>
          ))}
          <span className="pr-lane-hint">
            {lane === "velocity"
              ? t("Drag a bar to set a note's loudness")
              : lane === "sounds"
                ? voice?.kind === "diffsinger"
                  ? t("Drag a phoneme's left edge to move where it starts · click to spell the word · double-click to reset")
                  : t("Drag a sound's left edge to move its consonant · its dot sets the crossfade · click to pick another sound · double-click to reset")
                : t("Drag to draw · Alt-drag or right-drag to reset")}
          </span>
        </div>
      )}
      {!vocal && !plugin && (
        <div className="pr-lane-tabs" role="tablist" aria-label={t("Lane")}>
          {(["velocity", ...MAIN_LANES.map((l) => l.key), ...extraLanes] as const).map((key) => (
            <button key={key} type="button" role="tab" aria-selected={instrumentLane === key} data-has-events={lanesWithData.includes(key)}
              onClick={() => setInstrumentLane(key)}>
              {key === "velocity" ? t("Velocity") : t(laneInfo(key)!.name)}
            </button>
          ))}
          <Menu
            label={t("More controller lanes")}
            buttonClassName="pr-lane-more"
            buttonContent={<>{t("More")}<span aria-hidden="true"> ▾</span></>}
            items={[
              ...MORE_CCS.map((n) => ({ label: t(laneInfo(`cc${n}`)!.name), checked: instrumentLane === `cc${n}`, onSelect: () => setInstrumentLane(`cc${n}`) })),
              { separator: true as const },
              { label: t("Other CC number…"), onSelect: () => setOtherCc("") },
            ]}
          />
          {otherCc !== null && (
            <input
              className="pr-lane-cc"
              aria-label={t("CC number (0-127)")}
              inputMode="numeric"
              autoFocus
              placeholder="0-127"
              value={otherCc}
              onChange={(e) => setOtherCc(e.target.value.replace(/\D/g, "").slice(0, 3))}
              onBlur={() => setOtherCc(null)}
              onKeyDown={(e) => {
                e.stopPropagation();
                if (e.key === "Escape") setOtherCc(null);
                if (e.key !== "Enter") return;
                const info = laneInfo(`cc${Number(otherCc)}`);
                if (otherCc && info) {
                  setInstrumentLane(info.key);
                  setOtherCc(null);
                } else onNotice(t("A CC number is 0 to 127."));
              }}
            />
          )}
          <span className="pr-lane-hint">
            {controllerInfo ? t("Drag to draw (one step per grid line) · Alt-drag or right-drag to erase") : t("Drag a bar to set a note's loudness")}
          </span>
        </div>
      )}
      {controllerInfo ? (
        <ControllerLane
          key={controllerInfo.key}
          info={controllerInfo}
          events={toEvents(clip.controllers?.[controllerInfo.key])}
          notes={notes}
          pxPerBeat={pxPerBeat}
          width={width}
          grid={step}
          colour={track.colour}
          scroller={scroller}
          onCommit={(events, action) => commitControllers(controllerInfo.key, events, action)}
        />
      ) : lane === "sounds" && voice ? (
        <SoundLane
          kind={voice.kind}
          trackId={track.id}
          clipId={host ? undefined : clip.id}
          voicePath={voice.path}
          notes={notes}
          phonemes={lanePhonemes}
          pxPerBeat={pxPerBeat}
          width={width}
          scroller={scroller}
          toBeat={toBeat}
          toSeconds={toSeconds}
          onCommit={(next, action) => commit(next, action)}
        />
      ) : lane === "velocity" || lane === "sounds" ? (
        <VelocityLane
          notes={notes}
          selected={selected}
          pxPerBeat={pxPerBeat}
          width={width}
          scroller={scroller}
          onDown={onVelocityDown}
          onMove={onVelocityMove}
          onUp={onVelocityUp}
        />
      ) : (
        <ParamLane
          key={lane}
          param={lane}
          points={curve(lane)}
          notes={notes}
          pxPerBeat={pxPerBeat}
          width={width}
          colour={track.colour}
          scroller={scroller}
          onCommit={(points, action) => commitCurve(lane, points, action)}
        />
      )}
      </div>

      {vocal && sheetOpen && (
        <LyricSheet
          trackId={track.id}
          clips={(songClips ?? [{ ...clip, start: 0, offset: 0, length: Infinity }]).map((c) => ({
            id: c.id, start: c.start, length: c.length, offset: c.offset, notes: c.notes,
          }))}
          currentClipId={clip.id}
          timing={song}
          beatsPerBar={plugin ? beatsPerBar : undefined}
          language={track.vocal?.language ?? "ja"}
          onJump={jumpToLine}
          onOpenClip={onOpenClip}
          onNotice={onNotice}
          onClose={() => toggleSheet(false)}
        />
      )}
      {vocal && (
        <VocalInspector
          track={sung}
          notes={notes}
          selected={selected}
          secondsPerBeat={secondsPerBeat}
          onPreview={setNotes}
          onCommit={(next, action) => commit(next, action)}
          voice={host?.kind === "plugin" ? undefined : { onNotice, find: songClips && onOpenClip && { clips: songClips, onOpenClip } }}
        />
      )}
      </div>
    </section>
  );
}

/** Types one note's lyric in place. Enter keeps it, Tab / Shift+Tab keep it and move to the next /
    previous note, Escape cancels. */
function LyricField({ note, pxPerBeat, row, onDone }: { note: Note; pxPerBeat: number; row: number; onDone: (text: string | null, move: number) => void }) {
  const ref = useRef<HTMLInputElement>(null);
  const done = useRef(false);

  useEffect(() => {
    ref.current?.focus();
    ref.current?.select();
  }, []);

  const finish = (text: string | null, move: number) => {
    if (done.current) return;
    done.current = true;
    onDone(text, move);
  };

  return (
    <input
      ref={ref}
      className="pr-lyric-field"
      defaultValue={note.lyric ?? ""}
      aria-label="Lyric"
      spellCheck={false}
      autoComplete="off"
      style={{
        transform: `translate(${note.start * pxPerBeat}px, ${(127 - note.pitch + 0.5) * row - 13}px)`,
        width: Math.max(56, note.length * pxPerBeat),
      }}
      onPointerDown={(e) => e.stopPropagation()}
      onKeyDown={(e) => {
        e.stopPropagation(); // typing here must not trigger shortcuts
        if (e.key === "Enter") finish(e.currentTarget.value, 0);
        else if (e.key === "Escape") finish(null, 0);
        else if (e.key === "Tab") {
          e.preventDefault();
          finish(e.currentTarget.value, e.shiftKey ? -1 : 1);
        }
      }}
      onBlur={(e) => finish(e.currentTarget.value, 0)}
    />
  );
}

/** A lyric line for many notes at once ("さくら さくら", "sakura sakura", "ka ra o ke"). */
function LyricsPanel(props: { selectedCount: number; noteCount: number; language: string; onApply: (text: string, create: boolean) => void; onClose: () => void }) {
  const [text, setText] = useState("");
  const [create, setCreate] = useState(true);
  const ref = useRef<HTMLTextAreaElement>(null);
  useEffect(() => {
    ref.current?.focus();
  }, []);
  const target =
    props.selectedCount > 1 ? t("Fills the {count} selected notes, in time order", { count: props.selectedCount })
      : props.selectedCount === 1 ? t("Fills the selected note")
      : t("Fills all {count} notes, in time order", { count: props.noteCount });

  return (
    <div className="pr-lyrics" role="group" aria-label={t("Lyrics")}>
      <textarea
        ref={ref}
        className="pr-lyrics-text"
        rows={2}
        value={text}
        placeholder={
          props.language !== "en" && props.language !== "ja"
            ? t("Type or paste lyrics with a space between syllables. One per note; + holds a note.")
            : props.language === "en"
            ? t("Type or paste English lyrics: one word per note, and a note for each further syllable (amazing = 3 notes).")
            : t("Type or paste lyrics: kana (さくら) or romaji (sakura). One syllable per note; + holds a note.")
        }
        onChange={(e) => setText(e.target.value)}
        onKeyDown={(e) => {
          e.stopPropagation();
          if (e.key === "Enter" && (e.ctrlKey || !e.shiftKey)) {
            e.preventDefault();
            if (text.trim()) props.onApply(text, create);
          }
          if (e.key === "Escape") props.onClose();
        }}
      />
      <div className="pr-lyrics-actions">
        <span className="pr-lyrics-target">{target}</span>
        <label className="pr-lyrics-create" title={t("Syllables beyond the last note get new notes after it")}>
          <input type="checkbox" checked={create} onChange={(e) => setCreate(e.currentTarget.checked)} />
          {t("Add notes for extra syllables")}
        </label>
        <button type="button" className="text-button" onClick={props.onClose}>
          {t("Cancel")}
        </button>
        <button type="button" className="text-button" data-primary="true" disabled={!text.trim()} onClick={() => props.onApply(text, create)}>
          {t("Apply")}
        </button>
      </div>
    </div>
  );
}

function VelocityLane(props: {
  notes: Note[];
  selected: Set<number>;
  pxPerBeat: number;
  width: number;
  scroller: React.RefObject<HTMLDivElement | null>;
  onDown: (e: React.PointerEvent, index: number) => void;
  onMove: (e: React.PointerEvent) => void;
  onUp: (e: React.PointerEvent) => void;
}) {
  const inner = useRef<HTMLDivElement>(null);

  // Follow the grid's horizontal scroll.
  useEffect(() => {
    const el = props.scroller.current!;
    const sync = () => {
      if (inner.current) inner.current.style.transform = `translateX(${-el.scrollLeft}px)`;
    };
    el.addEventListener("scroll", sync, { passive: true });
    sync();
    return () => el.removeEventListener("scroll", sync);
  }, [props.scroller]);

  return (
    <div className="pr-velocity" style={{ height: VELOCITY_HEIGHT }}>
      <div className="pr-velocity-label">{t("Velocity")}</div>
      <div className="pr-velocity-track" onPointerMove={props.onMove} onPointerUp={props.onUp} >
        <div ref={inner} className="pr-velocity-inner" style={{ width: props.width }}>
          {props.notes.map((n, i) => (
            <div
              key={i}
              className="pr-velocity-bar"
              data-selected={props.selected.has(i)}
              style={{ left: n.start * props.pxPerBeat, height: `${(n.velocity / 127) * 100}%` }}
              onPointerDown={(e) => props.onDown(e, i)}
              title={t("Velocity {value}", { value: n.velocity })}
            />
          ))}
        </div>
      </div>
    </div>
  );
}

/** The plugin host's flat [beat, bpm, ...] as tempo changes. */
function pairsOf(flat: number[]): TempoChange[] {
  const out: TempoChange[] = [];
  for (let i = 0; i + 1 < flat.length; i += 2) out.push({ beat: flat[i], bpm: flat[i + 1] });
  return out;
}
