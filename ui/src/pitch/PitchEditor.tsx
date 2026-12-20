import { useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { AudioClipState, ProjectState } from "../bridge/protocol";
import { EditorPlayhead } from "../pianoroll/EditorPlayhead";
import "../pianoroll/pianoroll.css";
import { curveRuns, fittingZoom, noteBars, pitchName, pitchRange, ZOOMS, type FoundPitch } from "./pitch";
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
const KEYS_WIDTH = 64;
const RULER_HEIGHT = 22;
const NAMES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
const isBlack = (pitch: number) => [1, 3, 6, 8, 10].includes(pitch % 12);
const keyName = (pitch: number) => `${NAMES[pitch % 12]}${Math.floor(pitch / 12) - 1}`;


/**
 * An audio clip's pitch (time and pitch step 6, part 2): the notes and pitch curve found in its
 * recording, over the rows of a keyboard, where they play in the song and at the pitch they sound.
 * Read-only for now: moving notes is the next part. Opened from the clip's menu (Edit Pitch…).
 */
export function PitchEditor({ project, clipId, onClose, expanded, onToggleExpanded }: Props) {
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
  return <PitchView key={clipId} clip={found.clip} trackName={found.track.name} colour={found.track.colour} onClose={onClose}
    expanded={expanded} onToggleExpanded={onToggleExpanded} />;
}

type ViewProps = Omit<Props, "project" | "clipId" | "onNotice"> & { clip: AudioClipState; trackName: string; colour: string };

function PitchView({ clip, trackName, colour, onClose, expanded, onToggleExpanded }: ViewProps) {
  const [pitch, setPitch] = useState<FoundPitch | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [zoom, setZoom] = useState(6);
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
    // Asked again only for another file (the clip's id is the same clip).
  }, [clip.id, clip.peaks.key, clip.reversed]);

  // Escape closes (before the arrange view's keys).
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== "Escape" || (e.target as HTMLElement).closest("input, textarea, dialog, [role=menu]")) return;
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
  const bars = shown ? noteBars(clip, shown.notes, pxPerSecond, width) : [];
  const runs = shown ? curveRuns(clip, shown, pxPerSecond, width) : [];

  // Scroll to the first note once found (rows are centred on what was found, so only across).
  const scrolled = useRef(false);
  useEffect(() => {
    if (!pitch || scrolled.current || !scroller.current) return;
    scrolled.current = true;
    if (bars.length) scroller.current.scrollLeft = Math.max(0, bars[0].x - 40);
  }, [pitch, bars]);

  const zoomBy = (step: number) => setZoom(Math.min(ZOOMS.length - 1, Math.max(0, zoom + step)));

  const status = clip.reversed
    ? "A reversed clip's pitch isn't shown: turn Reverse off in its menu."
    : error
    ? error
    : !pitch
      ? "Finding the notes…"
      : pitch.notes.length === 0
        ? "No sung or played notes found in this clip."
        : `${pitch.notes.length} ${pitch.notes.length === 1 ? "note" : "notes"}`;

  const seconds = (s: number) => `${Math.floor(s / 60)}:${(s % 60).toFixed(s < 600 ? 1 : 0).padStart(4, "0")}`;
  const tickEvery = [0.5, 1, 2, 5, 10, 30, 60].find((t) => t * pxPerSecond >= 70) ?? 120;
  const ticks = Array.from({ length: Math.floor(clip.length / tickEvery) + 1 }, (_, i) => i * tickEvery);

  return (
    <section className="piano-roll pitch-view" aria-label={`Pitch: ${clip.name} on ${trackName}`} style={{ "--track-colour": colour } as React.CSSProperties}>
      <header className="piano-roll-bar">
        <span className="piano-roll-swatch" aria-hidden="true" />
        <span className="piano-roll-title">
          {clip.name}
          {clip.name !== trackName && <span> · {trackName}</span>}
          <span> · Pitch</span>
        </span>
        <span className="pitch-status" role="status" data-error={!!error}>
          {status}
        </span>
        <button type="button" className="icon-button" aria-label="Zoom out" title="Zoom out" disabled={zoom === 0} onClick={() => zoomBy(-1)}>
          <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8h10" /></svg>
        </button>
        <button type="button" className="icon-button" aria-label="Zoom in" title="Zoom in" disabled={zoom === ZOOMS.length - 1} onClick={() => zoomBy(1)}>
          <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8h10M8 3v10" /></svg>
        </button>
        <button
          type="button"
          className="icon-button"
          aria-pressed={expanded}
          aria-label={expanded ? "Show the arrangement again" : "Expand the editor to the whole window"}
          title={expanded ? "Restore (show the arrangement)" : "Expand to the whole window"}
          onClick={onToggleExpanded}
        >
          <svg viewBox="0 0 16 16" aria-hidden="true">
            {expanded ? <path d="M6 2v4H2M10 14v-4h4M6 6L2 2M10 10l4 4" /> : <path d="M2 6V2h4M14 10v4h-4M2 2l4 4M14 14l-4-4" />}
          </svg>
        </button>
        <button type="button" className="icon-button" aria-label="Close the pitch view (Esc)" title="Close (Esc)" onClick={onClose}>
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
            {bars.map((bar, i) => (
              <span
                key={i}
                className="pitch-note"
                style={{ left: bar.x, width: Math.max(2, bar.width), top: yOf(bar.pitch) - (ROW - 2) / 2 }}
                title={`${pitchName(bar.pitch)}, ${bar.note.length.toFixed(2)} s`}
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
