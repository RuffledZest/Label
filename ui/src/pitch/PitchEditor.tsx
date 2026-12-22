import { useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { AudioClipState, ProjectState } from "../bridge/protocol";
import { EditorPlayhead } from "../pianoroll/EditorPlayhead";
import "../pianoroll/pianoroll.css";
import { CHROMATIC, curveRuns, scaleOfKey, draggedShift, driftsOf, editsFor, fittingZoom, inScale, KEY_NAMES, noteBars, pitchName, pitchRange, SCALE_KINDS, shiftsOf, tunedShift, ZOOMS, type FoundPitch, type PitchEdit, type Scale } from "./pitch";
import "./pitch.css";

type Props = {
  project: ProjectState;
  clipId: string;
  onClose: () => void;
  onNotice: (message: string) => void;
  expanded: boolean;
  onToggleExpanded: () => void;
};

const ROW = 14; // px per semitone, as the piano roll
const AMOUNTS = [1, 0.75, 0.5];

/** The amount chosen for tuning, kept while Label runs (the view remounts per clip). The scale is
 *  the song's key (saved with it). */
let amountChoice = 1;
const KEYS_WIDTH = 64;
const RULER_HEIGHT = 22;
const NAMES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
const isBlack = (pitch: number) => [1, 3, 6, 8, 10].includes(pitch % 12);
const keyName = (pitch: number) => `${NAMES[pitch % 12]}${Math.floor(pitch / 12) - 1}`;


/**
 * An audio clip's pitch (time and pitch step 6, part 2): the notes and pitch curve found in its
 * recording, over the rows of a keyboard, where they play in the song and at the pitch they sound.
 * Drag a note to move it (it lands on a whole semitone; Alt: freely), double-click to tune it to
 * the nearest note of the chosen scale (Chromatic: any semitone), arrows move a focused note a
 * semitone (Shift: 10 cents), F flattens its drift (again: as sung), Delete puts it back; Tune All
 * tunes every note by the chosen amount, Flatten Drift flattens every note's slow wander by it
 * (vibrato stays), Reset puts them all back, Compare plays the recording as sung (edits kept).
 * Notes outside the scale (the song's key, saved with it) are shaded. Each change is one undo step; the
 * clip plays the corrected copy once it's made. Opened from the clip's menu (Edit Pitch…).
 */
export function PitchEditor({ project, clipId, onClose, onNotice, expanded, onToggleExpanded }: Props) {
  const found = useMemo(() => {
    for (const track of project.tracks)
      for (const clip of track.clips) if (clip.id === clipId && clip.kind === "audio") return { track, clip };
    return null;
  }, [project, clipId]);

  // The clip went (deleted, undone away): nothing to show.
  useEffect(() => {
    if (!found) onClose();
  }, [found, onClose]);

  if (!found) return null;
  return <PitchView key={clipId} clip={found.clip} trackName={found.track.name} colour={found.track.colour} songKey={project.key} onClose={onClose}
    onNotice={onNotice} expanded={expanded} onToggleExpanded={onToggleExpanded} />;
}

type ViewProps = Omit<Props, "project" | "clipId"> & { clip: AudioClipState; trackName: string; colour: string; songKey: ProjectState["key"] };

function PitchView({ clip, trackName, colour, songKey, onClose, onNotice, expanded, onToggleExpanded }: ViewProps) {
  const [pitch, setPitch] = useState<FoundPitch | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [zoom, setZoom] = useState(6);
  const scale = scaleOfKey(songKey);
  const [amount, setAmountState] = useState(amountChoice);
  const setScale = (next: Scale) =>
    void send(next.steps.length === 12 ? { type: "song.setKey", scale: "Chromatic" } : { type: "song.setKey", root: next.root, scale: next.name }).then(
      (r) => !r.ok && onNotice(r.error),
    );
  const setAmount = (next: number) => setAmountState((amountChoice = next));
  const scroller = useRef<HTMLDivElement>(null);

  // Opens with the whole clip in view.
  useLayoutEffect(() => {
    const room = (scroller.current?.clientWidth ?? 0) - KEYS_WIDTH - 16;
    if (room > 0) setZoom(fittingZoom(clip.length, room));
    // Only when it opens: zooming is the user's after that.
    // (clip.length is read once.)
  }, []);
  const pxPerSecond = ZOOMS[zoom];

  // Its notes, found in the background the first time a file is looked at.
  useEffect(() => {
    // A new file (or the first look): nothing shown until its own answer comes.
    setPitch(null);
    setError(null);
    if (clip.reversed) return;
    let current = true;
    void send({ type: "clip.pitch", id: clip.id }).then((r) => {
      if (!current) return;
      if (r.ok) setPitch({ framePeriod: r.framePeriod, hz: r.hz, notes: r.notes });
      else setError(r.error);
    });
    return () => {
      current = false;
    };
    // Asked again only for another recording (a file relinked, say): pitch edits make a new
    // corrected copy (a new waveform) but leave the recording, and its notes, as they were.
  }, [clip.id, clip.reversed, clip.pitchOriginal]);

  // Compare is for listening while the view is open: it ends when the view closes or shows another
  // clip (also when the clip is deleted: the engine forgets it then too). `compareAsked` covers a
  // press whose answer hasn't come yet.
  const comparing = useRef(clip.pitchComparing);
  comparing.current = clip.pitchComparing;
  const compareAsked = useRef(false);
  useEffect(() => {
    const id = clip.id;
    return () => {
      if (comparing.current || compareAsked.current) void send({ type: "clip.pitchCompare", id, on: false });
    };
  }, [clip.id]);
  const toggleCompare = () => {
    const on = !clip.pitchComparing;
    compareAsked.current = on;
    void send({ type: "clip.pitchCompare", id: clip.id, on }).then((r) => !r.ok && onNotice(r.error));
  };

  // Escape closes (before the arrange view's keys).
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== "Escape" || (e.target as HTMLElement).closest("input, textarea, dialog, [role=menu], .browser")) return;
      e.preventDefault();
      e.stopPropagation();
      onClose();
    };
    window.addEventListener("keydown", onKey, true);
    return () => window.removeEventListener("keydown", onKey, true);
  }, [onClose]);

  const width = Math.max(1, clip.length * pxPerSecond);
  const [lo, hi] = pitch ? pitchRange(pitch, clip.pitch) : [45, 69];
  const rows = hi - lo + 1;
  const height = rows * ROW;
  /** The top of a pitch's row's middle, in the grid. */
  const yOf = (midi: number) => (hi - midi + 0.5) * ROW;

  const shown = clip.reversed ? null : pitch;
  const edits = clip.pitchEdits as PitchEdit[];
  const savedShifts = shown ? shiftsOf(shown.notes, edits) : [];
  const savedDrifts = shown ? driftsOf(shown.notes, edits) : [];
  // A note being dragged: its shift so far (the bar and curve follow; sent on release).
  const [drag, setDrag] = useState<{ index: number; shift: number } | null>(null);
  const dragStart = useRef<{ index: number; y: number; moved: boolean } | null>(null);
  const shifts = drag ? savedShifts.map((v, i) => (i === drag.index ? drag.shift : v)) : savedShifts;
  const shownEdits = shown && drag ? editsFor(shown.notes, shifts, edits, savedDrifts) : edits;
  const bars = shown ? noteBars(clip, shown.notes, pxPerSecond, width, shifts) : [];
  const runs = shown ? curveRuns(clip, shown, pxPerSecond, width, shownEdits) : [];
  const heard = (index: number) => (shown ? shown.notes[index].pitch + clip.pitch : 0);

  /** Sends every note's shift and drift flattening as the clip's edits (one undo step). */
  const save = (next: number[], drifts = savedDrifts) => {
    if (!shown) return Promise.resolve();
    const nextEdits = editsFor(shown.notes, next, edits, drifts);
    // Nothing changes (every note already where it would go): no undo step, nothing to render.
    if (JSON.stringify(nextEdits) === JSON.stringify(edits)) return Promise.resolve();
    return send({ type: "clip.setPitchEdits", id: clip.id, edits: nextEdits }).then((r) => {
      if (!r.ok) onNotice(r.error);
    });
  };
  const moveNote = (index: number, shift: number) => save(savedShifts.map((v, i) => (i === index ? shift : v)));
  const flattenNote = (index: number, drift: number) => save(savedShifts, savedDrifts.map((v, i) => (i === index ? drift : v)));
  const movedCount = savedShifts.filter((v) => v !== 0).length;
  const flattenedCount = savedDrifts.filter((v) => v > 0).length;

  // Scroll to the first note once found (rows are centred on what was found, so only across).
  const scrolled = useRef(false);
  useEffect(() => {
    if (!pitch || scrolled.current || !scroller.current) return;
    scrolled.current = true;
    if (bars.length) scroller.current.scrollLeft = Math.max(0, bars[0].x - 40);
  }, [pitch, bars]);

  const zoomBy = (step: number) => setZoom(Math.min(ZOOMS.length - 1, Math.max(0, zoom + step)));

  const status = clip.reversed
    ? t("A reversed clip's pitch isn't shown: turn Reverse off in its menu.")
    : error
    ? error
    : !pitch
      ? t("Finding the notes…")
      : pitch.notes.length === 0
        ? t("No sung or played notes found in this clip.")
        : clip.pitchComparing
          ? t("Comparing: the clip plays the recording as sung (Compare again for your edits).")
          : clip.pitchFailed
          ? t("The corrected audio couldn't be made, so the clip plays its recording. Undo, or try other edits.")
          : clip.pitchRendering
          ? t("Making the corrected audio…")
          : t(pitch.notes.length === 1 ? "1 note" : "{count} notes", { count: pitch.notes.length }) +
            (movedCount ? t(", {count} moved", { count: movedCount }) : "") +
            (flattenedCount ? t(", {count} flattened", { count: flattenedCount }) : "") +
            " · " + t("drag a note to move it (Alt: freely), double-click to tune it, F to flatten its drift");

  const seconds = (s: number) => `${Math.floor(s / 60)}:${(s % 60).toFixed(s < 600 ? 1 : 0).padStart(4, "0")}`;
  const tickEvery = [0.5, 1, 2, 5, 10, 30, 60].find((t) => t * pxPerSecond >= 70) ?? 120;
  const ticks = Array.from({ length: Math.floor(clip.length / tickEvery) + 1 }, (_, i) => i * tickEvery);

  return (
    <section className="piano-roll pitch-view" aria-label={t("Pitch: {clip} on {track}", { clip: clip.name, track: trackName })} style={{ "--track-colour": colour } as React.CSSProperties}>
      <header className="piano-roll-bar">
        <span className="piano-roll-swatch" aria-hidden="true" />
        <span className="piano-roll-title">
          {clip.name}
          {clip.name !== trackName && <span> · {trackName}</span>}
          <span> · Pitch</span>
        </span>
        <span className="pitch-status" role="status" data-error={!!error || clip.pitchFailed}>
          {status}
        </span>
        <select
          className="pitch-select"
          aria-label={t("Key")}
          title={t("The key notes are tuned to")}
          value={scale.steps.length === 12 ? "" : String(scale.root)}
          disabled={scale.steps.length === 12}
          onChange={(e) => setScale({ ...scale, root: Number(e.target.value) })}
        >
          {scale.steps.length === 12 && <option value="">–</option>}
          {KEY_NAMES.map((name, root) => (
            <option key={root} value={root}>
              {name}
            </option>
          ))}
        </select>
        <select
          className="pitch-select"
          aria-label={t("Scale")}
          title={t("Tune to every semitone (Chromatic), or to a scale's notes")}
          value={scale.name}
          onChange={(e) => {
            const kind = SCALE_KINDS.find((k) => k.name === e.target.value);
            setScale(kind ? { name: kind.name, root: scale.steps.length === 12 ? 0 : scale.root, steps: kind.steps } : CHROMATIC);
          }}
        >
          <option value="Chromatic">{t("Chromatic")}</option>
          {SCALE_KINDS.map((k) => (
            <option key={k.name} value={k.name}>
              {t(k.name)}
            </option>
          ))}
        </select>
        <select className="pitch-select" aria-label={t("Tuning amount")} title={t("How far Tune All moves each note toward its note, and how much Flatten Drift (and F) flattens")} value={amount} onChange={(e) => setAmount(Number(e.target.value))}>
          {AMOUNTS.map((a) => (
            <option key={a} value={a}>
              {Math.round(a * 100)}%
            </option>
          ))}
        </select>
        <button
          type="button"
          className="text-button"
          disabled={!shown || shown.notes.length === 0}
          title={t(amount === 1 ? "Move every note onto the nearest note of {scale}, from where it is now" : "Move every note {percent} of the way to the nearest note of {scale}, from where it is now", { percent: `${Math.round(amount * 100)}%`, scale: scale.steps.length === 12 ? t("the chromatic scale") : `${KEY_NAMES[scale.root]} ${t(scale.name)}` })}
          onClick={() => shown && void save(shown.notes.map((_, i) => tunedShift(scale, heard(i), savedShifts[i], amount)))}
        >
          {t("Tune All")}
        </button>
        <button
          type="button"
          className="text-button"
          disabled={!shown || shown.notes.length === 0}
          title={t(amount === 1 ? "Flatten all of every note's slow wander in pitch, toward its centre (vibrato stays as sung)" : "Flatten {percent} of every note's slow wander in pitch, toward its centre (vibrato stays as sung)", { percent: `${Math.round(amount * 100)}%` })}
          onClick={() => shown && void save(savedShifts, shown.notes.map(() => amount))}
        >
          {t("Flatten Drift")}
        </button>
        <button
          type="button"
          className="text-button"
          aria-pressed={clip.pitchComparing}
          disabled={edits.length === 0 && !clip.pitchComparing}
          title={t("Play the recording as it was sung, to compare (your edits are kept)")}
          onClick={toggleCompare}
        >
          {t("Compare")}
        </button>
        <button type="button" className="text-button" disabled={edits.length === 0} title={t("Put every note back as recorded (pitch and drift)")} onClick={() => void save([], [])}>
          {t("Reset")}
        </button>
        <button type="button" className="icon-button" aria-label={t("Zoom out")} title={t("Zoom out")} disabled={zoom === 0} onClick={() => zoomBy(-1)}>
          <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8h10" /></svg>
        </button>
        <button type="button" className="icon-button" aria-label={t("Zoom in")} title={t("Zoom in")} disabled={zoom === ZOOMS.length - 1} onClick={() => zoomBy(1)}>
          <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8h10M8 3v10" /></svg>
        </button>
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
        <button type="button" className="icon-button" aria-label={t("Close the pitch view (Esc)")} title={t("Close (Esc)")} onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
      </header>

      <div ref={scroller} className="piano-roll-scroll">
        <div className="piano-roll-canvas" style={{ width: KEYS_WIDTH + width, height: RULER_HEIGHT + height }}>
          <div className="pr-ruler pitch-ruler" style={{ marginLeft: KEYS_WIDTH, width }} aria-hidden="true">
            {ticks.map((t) => (
              <span key={t} style={{ transform: `translateX(${t * pxPerSecond}px)` }}>
                {seconds(clip.start + t)}
              </span>
            ))}
          </div>
          <div className="pr-corner" />
          <EditorPlayhead xOf={(s) => KEYS_WIDTH + (s - clip.start) * pxPerSecond} height={RULER_HEIGHT + height} scroller={scroller} insetLeft={KEYS_WIDTH} />

          <div className="pr-keys" style={{ height }} aria-hidden="true">
            {Array.from({ length: rows }, (_, i) => hi - i).map((p) => (
              <span key={p} className="pr-key" data-black={isBlack(p)} style={{ top: (hi - p) * ROW }}>
                {p % 12 === 0 ? keyName(p) : ""}
              </span>
            ))}
          </div>

          <div
            className="pr-grid pitch-grid"
            style={{ left: KEYS_WIDTH, top: RULER_HEIGHT, width, height, "--row": `${ROW}px`, "--beat": `${tickEvery * pxPerSecond}px`, "--step": `${(tickEvery / 2) * pxPerSecond}px` } as React.CSSProperties}
          >
            {bars.map((bar) => (
              <span
                key={bar.index}
                className="pitch-note"
                role="slider"
                tabIndex={0}
                data-moved={bar.shift !== 0}
                data-flattened={savedDrifts[bar.index] > 0}
                data-out-of-scale={scale.steps.length < 12 && !inScale(scale, Math.round(bar.pitch))}
                data-dragging={drag?.index === bar.index}
                aria-label={t("Note {number}", { number: bar.index + 1 })}
                aria-valuemin={Math.round((heard(bar.index) - 24) * 100)}
                aria-valuemax={Math.round((heard(bar.index) + 24) * 100)}
                aria-valuenow={Math.round(bar.pitch * 100)}
                aria-valuetext={
                  pitchName(bar.pitch) +
                  (bar.shift ? t(bar.shift > 0 ? ", moved up {semitones} semitones" : ", moved down {semitones} semitones", { semitones: Math.abs(bar.shift).toFixed(2) }) : "") +
                  (savedDrifts[bar.index] > 0 ? t(", drift flattened {percent}%", { percent: Math.round(savedDrifts[bar.index] * 100) }) : "")
                }
                style={{ left: bar.x, width: Math.max(2, bar.width), top: yOf(bar.pitch) - (ROW - 2) / 2 }}
                title={`${pitchName(bar.pitch)}, ${bar.note.length.toFixed(2)} s${bar.shift ? ` (${t("sung {note}", { note: pitchName(heard(bar.index)) })})` : ""}. ${t("Drag to move (Alt: freely); double-click to tune; arrows: a semitone (Shift: 10 cents); F: flatten drift; Delete: as sung")}`}
                onPointerDown={(e) => {
                  if (e.button !== 0) return;
                  e.stopPropagation();
                  e.currentTarget.setPointerCapture(e.pointerId);
                  dragStart.current = { index: bar.index, y: e.clientY, moved: false };
                }}
                onPointerMove={(e) => {
                  const d = dragStart.current;
                  if (!d) return;
                  d.moved = d.moved || Math.abs(e.clientY - d.y) >= 3;
                  if (d.moved) setDrag({ index: d.index, shift: draggedShift(heard(d.index), savedShifts[d.index], (d.y - e.clientY) / ROW, e.altKey) });
                }}
                onPointerUp={(e) => {
                  const d = dragStart.current;
                  dragStart.current = null;
                  if (!d?.moved) return setDrag(null);
                  const shift = draggedShift(heard(d.index), savedShifts[d.index], (d.y - e.clientY) / ROW, e.altKey);
                  void moveNote(d.index, shift).finally(() => setDrag(null));
                }}
                onPointerCancel={() => {
                  dragStart.current = null;
                  setDrag(null);
                }}
                onDoubleClick={(e) => {
                  e.stopPropagation();
                  void moveNote(bar.index, tunedShift(scale, heard(bar.index), savedShifts[bar.index]));
                }}
                onKeyDown={(e) => {
                  const step = e.key === "ArrowUp" ? 1 : e.key === "ArrowDown" ? -1 : 0;
                  if (step) {
                    e.preventDefault();
                    e.stopPropagation();
                    const now = savedShifts[bar.index];
                    void moveNote(bar.index, e.shiftKey ? draggedShift(heard(bar.index), now, step * 0.1, true) : draggedShift(heard(bar.index), now, step, false));
                  } else if ((e.key === "f" || e.key === "F") && !e.ctrlKey && !e.metaKey && !e.altKey) {
                    // Flattened by the chosen amount; pressed again, as sung.
                    e.preventDefault();
                    e.stopPropagation();
                    void flattenNote(bar.index, savedDrifts[bar.index] > 0 ? 0 : amount);
                  } else if (e.key === "Delete" || e.key === "Backspace") {
                    e.preventDefault();
                    e.stopPropagation();
                    if (savedShifts[bar.index] !== 0 || savedDrifts[bar.index] > 0) void save(savedShifts.map((v, i) => (i === bar.index ? 0 : v)), savedDrifts.map((v, i) => (i === bar.index ? 0 : v)));
                  }
                }}
              />
            ))}
            <svg className="pitch-curve" width={width} height={height} aria-hidden="true">
              {runs.map((run, i) => (
                <polyline key={i} points={run.map((p) => `${p.x.toFixed(1)},${yOf(p.pitch).toFixed(1)}`).join(" ")} />
              ))}
            </svg>
          </div>
        </div>
      </div>
    </section>
  );
}
