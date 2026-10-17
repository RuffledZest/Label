import { useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { MidiClipState, Note, ProjectState, TrackState } from "../bridge/protocol";
import "./pianoroll.css";

type Props = {
  project: ProjectState;
  clipId: string;
  onClose: () => void;
  onNotice: (message: string) => void;
};

const ROW = 14;            // px per semitone row
const KEYS_WIDTH = 64;     // keyboard column
const RULER_HEIGHT = 22;
const VELOCITY_HEIGHT = 64;
const EDGE = 6;            // px grab zone for resizing a note
const MIN_LENGTH = 1 / 16; // beats
const NAMES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
const isBlack = (pitch: number) => [1, 3, 6, 8, 10].includes(pitch % 12);
const BLACK_ROWS = Array.from({ length: 128 }, (_, p) => p).filter(isBlack);
const noteName = (pitch: number) => `${NAMES[pitch % 12]}${Math.floor(pitch / 12) - 1}`;

type Drag =
  | { kind: "move" | "resize"; x0: number; y0: number; origin: Note[]; indices: number[]; started: boolean; auditioned: number; created?: boolean }
  | { kind: "velocity"; index: number; laneTop: number };

/** Finest musical step whose grid lines are at least 10 px apart. */
function gridStep(pxPerBeat: number) {
  for (const step of [1 / 8, 1 / 4, 1 / 2, 1]) if (step * pxPerBeat >= 10) return step;
  return 4;
}

export function PianoRoll({ project, clipId, onClose, onNotice }: Props) {
  const found = useMemo(() => {
    for (const track of project.tracks)
      for (const clip of track.clips) if (clip.id === clipId && clip.kind === "midi") return { track, clip };
    return null;
  }, [project, clipId]);

  // The clip was deleted (or undone away): nothing to edit.
  useEffect(() => {
    if (!found) onClose();
  }, [found, onClose]);

  if (!found) return null;
  return <Editor key={clipId} track={found.track} clip={found.clip} project={project} onClose={onClose} onNotice={onNotice} />;
}

function Editor({ track, clip, project, onClose, onNotice }: { track: TrackState; clip: MidiClipState } & Omit<Props, "clipId">) {
  const scroller = useRef<HTMLDivElement>(null);
  const [notes, setNotes] = useState<Note[]>(clip.notes);
  const [selected, setSelected] = useState<Set<number>>(new Set());
  const [pxPerBeat, setPxPerBeat] = useState(64);
  const drag = useRef<Drag | null>(null);
  const lastLength = useRef(1);

  const secondsPerBeat = 60 / project.bpm;
  const beatsPerBar = project.timeSignature[0] * (4 / project.timeSignature[1]);
  // The clip plays the notes between these beats (offset trims its start).
  const regionStart = clip.offset / secondsPerBeat;
  const regionEnd = regionStart + clip.length / secondsPerBeat;
  const contentBeats = Math.max(regionEnd, ...notes.map((n) => n.start + n.length)) + beatsPerBar * 4;
  const step = gridStep(pxPerBeat);

  // A new song state replaces the local copy, unless a gesture is in progress.
  useEffect(() => {
    if (!drag.current) setNotes(clip.notes);
  }, [clip.notes]);

  // Open scrolled to the notes (or middle C), with the clip's start in view.
  useLayoutEffect(() => {
    const el = scroller.current!;
    const pitches = clip.notes.map((n) => n.pitch);
    const centre = pitches.length ? (Math.min(...pitches) + Math.max(...pitches)) / 2 : 60;
    el.scrollTop = (127 - centre) * ROW - el.clientHeight / 2;
    el.scrollLeft = Math.max(0, regionStart * pxPerBeat - 24);
    // Only when opening this clip.
  }, []);

  const audition = (pitch: number, velocity = 100) =>
    send({ type: "track.audition", id: track.id, pitch, velocity, durationMs: 220 });

  const commit = async (next: Note[], action: string) => {
    setNotes(next);
    const reply = await send({ type: "clip.setNotes", id: clip.id, notes: next, action });
    if (!reply.ok) {
      onNotice(reply.error);
      setNotes(clip.notes);
    }
  };

  const snapBeat = (beat: number, free: boolean) => (free ? Math.max(0, beat) : Math.max(0, Math.round(beat / step) * step));

  const pointToNote = (e: { clientX: number; clientY: number }) => {
    const rect = scroller.current!.getBoundingClientRect();
    const x = e.clientX - rect.left + scroller.current!.scrollLeft - KEYS_WIDTH;
    const y = e.clientY - rect.top + scroller.current!.scrollTop - RULER_HEIGHT;
    return { beat: x / pxPerBeat, pitch: Math.max(0, Math.min(127, 127 - Math.floor(y / ROW))) };
  };

  // ---- Keyboard: handled before the arrange view's shortcuts --------------
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.target as HTMLElement).closest("input, textarea, dialog, [role=menu]")) return;
      const ctrl = e.ctrlKey || e.metaKey;
      const sel = [...selected];
      const handled = () => {
        e.preventDefault();
        e.stopPropagation();
      };

      if (e.key === "Escape") {
        handled();
        if (sel.length) setSelected(new Set());
        else onClose();
        return;
      }
      if (ctrl && e.key.toLowerCase() === "a") {
        handled();
        setSelected(new Set(notes.map((_, i) => i)));
        return;
      }
      // While editing notes, Delete must never fall through and delete the whole clip.
      if (!sel.length) {
        if (e.key === "Delete" || e.key === "Backspace") handled();
        return;
      }

      if (e.key === "Delete" || e.key === "Backspace") {
        handled();
        setSelected(new Set());
        commit(notes.filter((_, i) => !selected.has(i)), sel.length > 1 ? "Delete Notes" : "Delete Note");
      } else if (e.key === "ArrowUp" || e.key === "ArrowDown") {
        handled();
        const by = (e.key === "ArrowUp" ? 1 : -1) * (e.shiftKey ? 12 : 1);
        const next = notes.map((n, i) => (selected.has(i) ? { ...n, pitch: Math.max(0, Math.min(127, n.pitch + by)) } : n));
        audition(next[sel[0]].pitch);
        commit(next, "Transpose");
      } else if (e.key.toLowerCase() === "q" && !ctrl) {
        handled();
        commit(notes.map((n, i) => (selected.has(i) ? { ...n, start: Math.round(n.start / step) * step } : n)), "Quantize");
      }
    };
    window.addEventListener("keydown", onKey, true);
    return () => window.removeEventListener("keydown", onKey, true);
  });

  // ---- Notes: create, select, move, resize ---------------------------------
  const onGridPointerDown = (e: React.PointerEvent) => {
    if (e.button !== 0) return;
    const target = e.target as HTMLElement;
    const index = target.dataset.note !== undefined ? Number(target.dataset.note) : -1;
    e.currentTarget.setPointerCapture(e.pointerId);

    if (index < 0) {
      // Empty space: add a note (last used length), then dragging right sets its length.
      const { beat, pitch } = pointToNote(e);
      const start = e.altKey ? Math.max(0, beat) : Math.floor(beat / step) * step;
      const note: Note = { pitch, start, length: lastLength.current, velocity: 100 };
      const next = [...notes, note];
      setNotes(next);
      setSelected(new Set([next.length - 1]));
      audition(pitch);
      drag.current = { kind: "resize", x0: e.clientX, y0: e.clientY, origin: next, indices: [next.length - 1], started: true, auditioned: pitch, created: true };
      return;
    }

    let nextSelected = selected;
    if (e.shiftKey) {
      nextSelected = new Set(selected);
      if (nextSelected.has(index)) nextSelected.delete(index);
      else nextSelected.add(index);
    } else if (!selected.has(index)) {
      nextSelected = new Set([index]);
    }
    setSelected(nextSelected);

    const rect = target.getBoundingClientRect();
    const resize = e.clientX > rect.right - EDGE && rect.width > EDGE * 2;
    audition(notes[index].pitch, notes[index].velocity);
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
      const dPitch = -Math.round((e.clientY - d.y0) / ROW);
      const lead = d.origin[d.indices[0]];
      const shift = snapBeat(lead.start + dBeats, free) - lead.start;
      return d.origin.map((n, i) =>
        d.indices.includes(i)
          ? { ...n, start: Math.max(0, n.start + shift), pitch: Math.max(0, Math.min(127, n.pitch + dPitch)) }
          : n,
      );
    }

    return d.origin.map((n, i) => {
      if (!d.indices.includes(i)) return n;
      const end = snapBeat(n.start + n.length + dBeats, free);
      return { ...n, length: Math.max(free ? MIN_LENGTH : step, end - n.start) };
    });
  };

  const onGridPointerMove = (e: React.PointerEvent) => {
    const d = drag.current;
    if (!d || d.kind === "velocity") {
      const t = e.target as HTMLElement;
      if (t.dataset.note !== undefined) {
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
      audition(leadPitch);
    }
    setNotes(next);
  };

  // The final state comes from the release position itself, not the last render:
  // a quick release can arrive before React has drawn the last move.
  const onGridPointerUp = (e: React.PointerEvent) => {
    const d = drag.current;
    drag.current = null;
    if (!d || d.kind === "velocity") return;

    const final = d.started ? applyDrag(d, e) : d.origin;

    // The next new note gets the length of the last one drawn or resized.
    if (d.kind === "resize" && d.indices.length === 1) lastLength.current = final[d.indices[0]].length;

    if (d.created) commit(final, "Add Note");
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
    const onWheel = (e: WheelEvent) => {
      if (!e.ctrlKey) return;
      e.preventDefault();
      setPxPerBeat((p) => Math.min(400, Math.max(12, p * Math.exp(-e.deltaY * 0.0015))));
    };
    el.addEventListener("wheel", onWheel, { passive: false });
    return () => el.removeEventListener("wheel", onWheel);
  }, []);

  const width = contentBeats * pxPerBeat;
  const height = 128 * ROW;
  const bars = Array.from({ length: Math.ceil(contentBeats / beatsPerBar) }, (_, i) => i);

  return (
    <section className="piano-roll" aria-label={`Piano roll: ${clip.name} on ${track.name}`} style={{ "--track-colour": track.colour } as React.CSSProperties}>
      <header className="piano-roll-bar">
        <span className="piano-roll-swatch" aria-hidden="true" />
        <span className="piano-roll-title">
          {clip.name} <span>· {track.name}</span>
        </span>
        <span className="piano-roll-hint">Click to add · drag to move · edge to resize · Shift-click to select more · Q quantize · ↑↓ transpose · Alt free</span>
        <button
          type="button"
          className="text-button"
          disabled={!selected.size}
          onClick={() => commit(notes.map((n, i) => (selected.has(i) ? { ...n, start: Math.round(n.start / step) * step } : n)), "Quantize")}
        >
          Quantize
        </button>
        <button type="button" className="icon-button" aria-label="Close piano roll (Esc)" title="Close (Esc)" onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
      </header>

      <div ref={scroller} className="piano-roll-scroll">
        <div className="piano-roll-canvas" style={{ width: KEYS_WIDTH + width, height: RULER_HEIGHT + height }}>
          {/* Ruler */}
          <div className="pr-ruler" style={{ marginLeft: KEYS_WIDTH, width }}>
            {bars.map((b) => (
              <span key={b} style={{ transform: `translateX(${b * beatsPerBar * pxPerBeat}px)` }}>
                {b + 1}
              </span>
            ))}
          </div>
          <div className="pr-corner" />

          {/* Keyboard */}
          <div className="pr-keys" style={{ height }}>
            {Array.from({ length: 128 }, (_, i) => 127 - i).map((pitch) => (
              <button
                key={pitch}
                type="button"
                tabIndex={-1}
                className="pr-key"
                data-black={isBlack(pitch)}
                style={{ top: (127 - pitch) * ROW }}
                onPointerDown={() => audition(pitch)}
                aria-label={noteName(pitch)}
              >
                {pitch % 12 === 0 ? noteName(pitch) : ""}
              </button>
            ))}
          </div>

          {/* Grid + notes */}
          <div
            className="pr-grid"
            style={
              {
                left: KEYS_WIDTH,
                top: RULER_HEIGHT,
                width,
                height,
                "--beat": `${pxPerBeat}px`,
                "--bar": `${pxPerBeat * beatsPerBar}px`,
                "--step": `${pxPerBeat * step}px`,
                "--row": `${ROW}px`,
              } as React.CSSProperties
            }
            onPointerDown={onGridPointerDown}
            onPointerMove={onGridPointerMove}
            onPointerUp={onGridPointerUp}
            onPointerCancel={() => {
              drag.current = null;
              setNotes(clip.notes);
            }}
          >
            {BLACK_ROWS.map((pitch) => (
              <div key={pitch} className="pr-black-row" style={{ top: (127 - pitch) * ROW }} />
            ))}
            <div className="pr-outside" style={{ width: regionStart * pxPerBeat }} />
            <div className="pr-outside" style={{ left: regionEnd * pxPerBeat, right: 0 }} />
            {notes.map((n, i) => (
              <div
                key={i}
                data-note={i}
                className="pr-note"
                data-selected={selected.has(i)}
                style={{
                  transform: `translate(${n.start * pxPerBeat}px, ${(127 - n.pitch) * ROW}px)`,
                  width: Math.max(3, n.length * pxPerBeat - 1),
                  opacity: 0.45 + 0.55 * (n.velocity / 127),
                }}
                title={`${noteName(n.pitch)} · velocity ${n.velocity}`}
              />
            ))}
          </div>
        </div>
      </div>

      {/* Velocity lane, scrolled with the grid */}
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
    </section>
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
      <div className="pr-velocity-label">Velocity</div>
      <div className="pr-velocity-track" onPointerMove={props.onMove} onPointerUp={props.onUp} >
        <div ref={inner} className="pr-velocity-inner" style={{ width: props.width }}>
          {props.notes.map((n, i) => (
            <div
              key={i}
              className="pr-velocity-bar"
              data-selected={props.selected.has(i)}
              style={{ left: n.start * props.pxPerBeat, height: `${(n.velocity / 127) * 100}%` }}
              onPointerDown={(e) => props.onDown(e, i)}
              title={`Velocity ${n.velocity}`}
            />
          ))}
        </div>
      </div>
    </div>
  );
}
