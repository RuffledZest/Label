import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { openContextMenu } from "../components/ContextMenu";
import { t } from "../i18n/i18n";
import { transport } from "../state/transport";
import { averageBeatSeconds, beatAt, bpmAtTime, formatBars, secondsAt, tempoPoints, type Grid, type Step } from "./time";

type Props = {
  grid: Grid;
  pxPerSecond: number;
  step: Step;
  onNotice: (message: string) => void;
};

/** Changes closer than this (beats) to their neighbours are refused by the engine (tempo::minGapBeats). */
const MIN_GAP = 1 / 16;
const DRAG_PX = 3;

const shownBpm = (bpm: number) => (Math.round(bpm * 100) / 100).toString();

/** A tempo field open on the lane: for an existing change (index) or a new one at a beat. */
type Editing = { index: number } | { beat: number; time: number };
type Drag = { index: number; pointerId: number; x0: number; time: number; moved: boolean };

/**
 * The tempo lane under the ruler (Vocal Pro step 6): one flag per tempo, the song's first at the
 * start. Double-click the lane to add a change there (type its tempo, Enter); drag a flag to move
 * it (snaps to the grid, Alt for free); double-click a flag or press Enter on it to change its
 * tempo; arrow keys nudge it (Up/Down: 1 BPM, Shift 10; Left/Right: a grid step); Delete removes
 * it. A flag's right-click menu makes its tempo glide to the next one: a wedge between the two, rising
 * or falling. Each change is one undo step, and clips and automation after it keep their beats.
 */
export function TempoLane({ grid, pxPerSecond, step, onNotice }: Props) {
  const segments = tempoPoints(grid);
  const [editing, setEditing] = useState<Editing | null>(null);
  const [drag, setDrag] = useState<Drag | null>(null);
  const ref = useRef<HTMLDivElement>(null);
  const flags = useRef<(HTMLButtonElement | null)[]>([]);
  const refocus = useRef<number | null>(null);

  // After an edit the flags re-render: keep the keyboard on the one being worked on.
  useEffect(() => {
    if (refocus.current === null) return;
    flags.current[Math.min(refocus.current, segments.length - 1)]?.focus();
    refocus.current = null;
  });

  const reply = (r: { ok: boolean; error?: string }) => {
    if (!r.ok) onNotice(r.error ?? t("The tempo couldn't be changed."));
  };
  const timeAt = (clientX: number) => Math.max(0, (clientX - ref.current!.getBoundingClientRect().left) / pxPerSecond);

  /** The beat a dragged change would land on: between its neighbours, on the tempo before it
      (moving a change doesn't move what comes before it). */
  const beatLength = (index: number) => {
    const before = segments[index - 1];
    return before.ramp ? averageBeatSeconds(before, segments[index].bpm) : before.secondsPerBeat;
  };
  const beatForMove = (index: number, time: number, free: boolean) => {
    const before = segments[index - 1];
    let beat = before.beat + (time - before.time) / beatLength(index);
    if (!free) beat = Math.round(beat / step.beats) * step.beats;
    const after = segments[index + 1]?.beat ?? Infinity;
    return Math.min(after - MIN_GAP, Math.max(before.beat + MIN_GAP, beat));
  };
  const timeOfBeat = (index: number, beat: number) => {
    const before = segments[index - 1];
    return before.time + (beat - before.beat) * beatLength(index);
  };

  const move = (index: number, beat: number) => {
    refocus.current = index;
    send({ type: "tempo.move", index, beat }).then(reply);
  };
  const setBpm = (index: number, bpm: number) => {
    refocus.current = index;
    send({ type: "tempo.set", index, bpm }).then(reply);
  };
  const remove = (index: number) => {
    refocus.current = index - 1;
    send({ type: "tempo.remove", index }).then(reply);
  };
  const setRamp = (index: number, ramp: boolean) => {
    refocus.current = index;
    send({ type: "tempo.ramp", index, ramp }).then(reply);
  };
  const add = (beat: number, bpm: number) => {
    send({ type: "tempo.add", beat, bpm }).then((r) => {
      if (!r.ok) return onNotice(r.error);
      const index = r.tempos.findIndex((t) => Math.abs(t.beat - beat) < 1e-6);
      if (index > 0) refocus.current = index;
    });
  };

  const commitField = (text: string) => {
    const was = editing;
    setEditing(null);
    if (!was) return;
    const bpm = Number(text.trim());
    if (!Number.isFinite(bpm) || bpm < 20 || bpm > 999) {
      if (text.trim() !== "") onNotice(t("Tempo must be between 20 and 999 BPM."));
      return;
    }
    if ("index" in was) {
      if (Math.abs(bpm - segments[was.index].bpm) > 1e-9) setBpm(was.index, bpm);
      else refocus.current = was.index;
    } else add(was.beat, bpm);
  };

  const fieldAt = editing && ("index" in editing ? segments[editing.index]?.time : editing.time);
  const fieldBpm = editing && ("index" in editing ? segments[editing.index]?.bpm : bpmAtTime(grid, editing.time + 1e-6));
  /** Opens the field for a new change where the lane was pointed at. */
  const addAt = (clientX: number, free: boolean) => {
    const grain = free ? 1 / 16 : step.beats;
    const beat = Math.round(beatAt(grid, timeAt(clientX)) / grain) * grain;
    if (beat < MIN_GAP) return onNotice(t("The song's first tempo is at the start: change it there, or add a change later in the song."));
    setEditing({ beat, time: secondsAt(grid, beat) });
  };

  return (
    <div
      ref={ref}
      className="tempo-lane"
      role="group"
      aria-label={t("Tempo changes. Double-click to add one.")}
      onDoubleClick={(e) => {
        if (e.target !== e.currentTarget) return;
        addAt(e.clientX, e.altKey);
      }}
      onContextMenu={(e) => {
        if (e.target !== e.currentTarget) return;
        const { clientX, altKey } = e;
        openContextMenu(e, t("Tempo"), [{ label: t("Add Tempo Change…"), onSelect: () => addAt(clientX, altKey) }]);
      }}
    >
      {segments.map((s, i) => {
        if (!s.ramp) return null;
        // While a flag beside it is dragged the wedge follows it.
        const at = (index: number) => (drag?.moved && drag.index === index ? drag.time : segments[index].time) * pxPerSecond;
        const to = segments[i + 1].bpm;
        return (
          <div
            key={`glide${i}`}
            className="tempo-glide"
            data-to={to > s.bpm ? "faster" : to < s.bpm ? "slower" : "same"}
            style={{ transform: `translateX(${at(i)}px)`, width: Math.max(0, at(i + 1) - at(i)) }}
          />
        );
      })}
      {segments.map((s, i) => {
        const dragged = drag?.index === i && drag.moved ? drag.time : null;
        const time = dragged ?? s.time;
        return (
          <button
            key={i}
            ref={(el) => {
              flags.current[i] = el;
            }}
            type="button"
            className="tempo-flag"
            data-first={i === 0}
            data-dragging={dragged !== null}
            style={{ transform: `translateX(${time * pxPerSecond}px)` }}
            aria-label={
              t(i === 0 ? "Song tempo {bpm} BPM at {position}" : "Tempo change {bpm} BPM at {position}", { bpm: shownBpm(s.bpm), position: formatBars(time, grid) }) +
              (s.ramp ? t(", gliding to {bpm} BPM", { bpm: shownBpm(segments[i + 1].bpm) }) : "")
            }
            title={
              i === 0
                ? t("The song's tempo from the start · double-click or Enter to change it")
                : t("Drag to move (Alt: off the grid) · double-click or Enter to change the tempo · Delete removes it")
            }
            onPointerDown={(e) => {
              if (e.button !== 0 || i === 0) return;
              e.currentTarget.setPointerCapture(e.pointerId);
              setDrag({ index: i, pointerId: e.pointerId, x0: e.clientX, time: s.time, moved: false });
            }}
            onPointerMove={(e) => {
              if (!drag || drag.index !== i || drag.pointerId !== e.pointerId) return;
              const moved = drag.moved || Math.abs(e.clientX - drag.x0) >= DRAG_PX;
              if (!moved) return;
              const beat = beatForMove(i, timeAt(e.clientX), e.altKey);
              setDrag({ ...drag, moved, time: timeOfBeat(i, beat) });
            }}
            onPointerUp={(e) => {
              if (!drag || drag.index !== i) return;
              setDrag(null);
              if (!drag.moved) return;
              const beat = beatForMove(i, timeAt(e.clientX), e.altKey);
              if (Math.abs(beat - s.beat) > 1e-9) move(i, beat);
            }}
            onPointerCancel={() => setDrag(null)}
            onDoubleClick={(e) => {
              e.stopPropagation();
              setEditing({ index: i });
            }}
            onContextMenu={(e) =>
              openContextMenu(e, t("Tempo"), [
                { label: t("Change Tempo…"), shortcut: "Enter", onSelect: () => setEditing({ index: i }) },
                { label: t("Glide to the Next Tempo"), checked: s.ramp, disabled: i + 1 >= segments.length, onSelect: () => setRamp(i, !s.ramp) },
                { separator: true },
                { label: t("Delete Tempo Change"), shortcut: "Delete", disabled: i === 0, onSelect: () => remove(i) },
              ])
            }
            onKeyDown={(e) => {
              if (e.key === "Enter") {
                e.preventDefault();
                setEditing({ index: i });
              } else if (e.key === "ArrowUp" || e.key === "ArrowDown") {
                e.preventDefault();
                e.stopPropagation();
                const by = (e.key === "ArrowUp" ? 1 : -1) * (e.shiftKey ? 10 : 1);
                setBpm(i, Math.min(999, Math.max(20, Math.round(s.bpm) + by)));
              } else if ((e.key === "ArrowLeft" || e.key === "ArrowRight") && i > 0) {
                e.preventDefault();
                e.stopPropagation();
                const target = Math.round(s.beat / step.beats) * step.beats + (e.key === "ArrowRight" ? step.beats : -step.beats);
                const beat = Math.min((segments[i + 1]?.beat ?? Infinity) - MIN_GAP, Math.max(segments[i - 1].beat + MIN_GAP, target));
                if (Math.abs(beat - s.beat) > 1e-9) move(i, beat);
              } else if ((e.key === "Delete" || e.key === "Backspace") && i > 0) {
                e.preventDefault();
                e.stopPropagation();
                remove(i);
              }
            }}
          >
            {shownBpm(s.bpm)}
          </button>
        );
      })}
      {editing && fieldAt !== undefined && fieldAt !== null && (
        <TempoField
          key={"index" in editing ? `i${editing.index}` : `b${editing.beat}`}
          x={fieldAt * pxPerSecond}
          bpm={fieldBpm ?? segments[0].bpm}
          label={"index" in editing ? t("Tempo in BPM") : t("New tempo at {position}, in BPM", { position: formatBars(fieldAt, grid) })}
          onCommit={commitField}
          onCancel={() => {
            if (editing && "index" in editing) refocus.current = editing.index;
            setEditing(null);
          }}
        />
      )}
    </div>
  );
}

/** The tempo typed in on the lane: Enter (or leaving it) applies, Escape cancels. */
function TempoField({ x, bpm, label, onCommit, onCancel }: { x: number; bpm: number; label: string; onCommit: (text: string) => void; onCancel: () => void }) {
  const input = useRef<HTMLInputElement>(null);
  const done = useRef(false);
  useEffect(() => {
    input.current?.focus();
    input.current?.select();
  }, []);
  return (
    <input
      ref={input}
      className="tempo-field"
      style={{ transform: `translateX(${x}px)` }}
      inputMode="decimal"
      defaultValue={shownBpm(bpm)}
      aria-label={label}
      onPointerDown={(e) => e.stopPropagation()}
      onDoubleClick={(e) => e.stopPropagation()}
      onBlur={(e) => {
        if (done.current) return;
        done.current = true;
        onCommit(e.currentTarget.value);
      }}
      onKeyDown={(e) => {
        e.stopPropagation();
        if (e.key === "Enter") {
          done.current = true;
          onCommit(e.currentTarget.value);
        } else if (e.key === "Escape") {
          done.current = true;
          onCancel();
        }
      }}
    />
  );
}

/** Adds a tempo change at the playhead (the lane's header button): opens nothing, just a change at
    the tempo already playing there, ready to edit. */
export function addTempoAtPlayhead(grid: Grid, step: Step, onNotice: (message: string) => void) {
  const beat = Math.round(beatAt(grid, transport.positionNow()) / step.beats) * step.beats;
  if (beat < MIN_GAP) return onNotice(t("Move the playhead into the song first: the first tempo is the song's own."));
  send({ type: "tempo.add", beat }).then((r) => {
    if (!r.ok) onNotice(r.error);
  });
}
