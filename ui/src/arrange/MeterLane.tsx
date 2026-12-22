import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { transport } from "../state/transport";
import { barAt, beatAt, beatOfBar, formatBars, MAX_BEATS, meterSegments, parseSignature, secondsAt, type Grid } from "./time";

type Props = {
  grid: Grid;
  pxPerSecond: number;
  onNotice: (message: string) => void;
};

const DRAG_PX = 3;

/** A field open on the lane: for an existing change (index) or a new one at a bar. */
type Editing = { index: number } | { bar: number };
type Drag = { index: number; pointerId: number; x0: number; bar: number; moved: boolean };

/**
 * The time-signature lane under the tempo lane (arranging step 2): a flag per time signature,
 * the song's own at bar 1. Double-click the lane to add a change at the bar there (type "3" or
 * "3/4", Enter); drag a flag to move it to another bar; double-click a flag or press Enter on it
 * to change it; Up/Down change its beats, Left/Right move it a bar; Delete removes it. The beat
 * (the bottom number) is the song's own: a change sets how many beats its bars have, so nothing
 * moves in time, only the bar lines. Each edit is one undo step.
 */
export function MeterLane({ grid, pxPerSecond, onNotice }: Props) {
  const meters = meterSegments(grid);
  const denominator = grid.timeSignature[1];
  const [editing, setEditing] = useState<Editing | null>(null);
  const [drag, setDrag] = useState<Drag | null>(null);
  const ref = useRef<HTMLDivElement>(null);
  const flags = useRef<(HTMLButtonElement | null)[]>([]);
  const refocus = useRef<number | null>(null);

  useEffect(() => {
    if (refocus.current === null) return;
    flags.current[Math.min(refocus.current, meters.length - 1)]?.focus();
    refocus.current = null;
  });

  const reply = (r: { ok: boolean; error?: string }) => {
    if (!r.ok) onNotice(r.error ?? t("The time signature couldn't be changed."));
  };
  const timeAt = (clientX: number) => Math.max(0, (clientX - ref.current!.getBoundingClientRect().left) / pxPerSecond);
  /** The bar line nearest a time (1-based bar number). */
  const barNear = (seconds: number) => {
    const beat = beatAt(grid, seconds);
    const at = barAt(grid, beat);
    return at.beatInBar > at.numerator / 2 ? at.bar + 1 : at.bar;
  };
  const timeOfBar = (bar: number) => secondsAt(grid, beatOfBar(grid, bar));
  const indexAtBar = (bar: number, list: { timeSignatures: { bar: number }[] }) => list.timeSignatures.findIndex((t) => t.bar === bar);

  const move = (index: number, bar: number) => {
    send({ type: "timeSignature.move", index, bar }).then((r) => {
      if (!r.ok) return onNotice(r.error);
      refocus.current = Math.max(0, indexAtBar(bar, r));
    });
  };
  const set = (index: number, numerator: number, den?: number) => {
    refocus.current = index;
    send({ type: "timeSignature.set", index, numerator, denominator: den ?? denominator }).then(reply);
  };
  const remove = (index: number) => {
    refocus.current = index - 1;
    send({ type: "timeSignature.remove", index }).then(reply);
  };
  const add = (bar: number, numerator: number) => {
    send({ type: "timeSignature.add", bar, numerator }).then((r) => {
      if (!r.ok) return onNotice(r.error);
      const index = indexAtBar(bar, r);
      if (index > 0) refocus.current = index;
    });
  };

  const commitField = (text: string) => {
    const was = editing;
    setEditing(null);
    if (!was) return;
    if (text.trim() === "") return;
    const sig = parseSignature(text);
    if (!sig) return onNotice(t("Type the beats in a bar (1 to {max}), like 3, or a signature like 3/4.", { max: MAX_BEATS }));
    if ("index" in was) {
      const m = meters[was.index];
      if (!m) return;
      if (sig.numerator === m.numerator && (sig.denominator ?? denominator) === denominator) {
        refocus.current = was.index;
        return;
      }
      set(was.index, sig.numerator, sig.denominator);
    } else {
      if (sig.denominator !== undefined && sig.denominator !== denominator)
        return onNotice(t("A change keeps the song's beat (the bottom number, {number}). Change the song's own signature at bar 1 to change it everywhere.", { number: denominator }));
      add(was.bar, sig.numerator);
    }
  };

  const fieldBar = editing && ("index" in editing ? meters[editing.index]?.bar : editing.bar);
  const fieldText = editing && ("index" in editing ? `${meters[editing.index]?.numerator}/${denominator}` : `${barAt(grid, beatOfBar(grid, editing.bar)).numerator}/${denominator}`);

  return (
    <div
      ref={ref}
      className="meter-lane"
      role="group"
      aria-label={t("Time signature changes. Double-click to add one at a bar.")}
      onDoubleClick={(e) => {
        if (e.target !== e.currentTarget) return;
        const bar = barNear(timeAt(e.clientX));
        if (bar <= 1) return onNotice(t("Bar 1 has the song's own time signature: change it there, or add a change at a later bar."));
        setEditing({ bar });
      }}
    >
      {meters.map((m, i) => {
        const draggedBar = drag?.index === i && drag.moved ? drag.bar : null;
        const time = timeOfBar(draggedBar ?? m.bar);
        const label = `${m.numerator}/${denominator}`;
        return (
          <button
            key={i}
            ref={(el) => {
              flags.current[i] = el;
            }}
            type="button"
            className="meter-flag"
            data-first={i === 0}
            data-dragging={draggedBar !== null}
            style={{ transform: `translateX(${time * pxPerSecond}px)` }}
            aria-label={t(i === 0 ? "Song time signature {signature} at bar {bar}" : "Time signature change {signature} at bar {bar}", { signature: label, bar: draggedBar ?? m.bar })}
            title={
              i === 0
                ? t("The song's time signature from bar 1 · double-click or Enter to change it (the bottom number changes it everywhere)")
                : t("Drag to another bar · double-click or Enter to change it · Up/Down: beats · Delete removes it")
            }
            onPointerDown={(e) => {
              if (e.button !== 0 || i === 0) return;
              e.currentTarget.setPointerCapture(e.pointerId);
              setDrag({ index: i, pointerId: e.pointerId, x0: e.clientX, bar: m.bar, moved: false });
            }}
            onPointerMove={(e) => {
              if (!drag || drag.index !== i || drag.pointerId !== e.pointerId) return;
              const moved = drag.moved || Math.abs(e.clientX - drag.x0) >= DRAG_PX;
              if (!moved) return;
              setDrag({ ...drag, moved, bar: Math.max(2, barNear(timeAt(e.clientX))) });
            }}
            onPointerUp={(e) => {
              if (!drag || drag.index !== i) return;
              setDrag(null);
              if (!drag.moved) return;
              const bar = Math.max(2, barNear(timeAt(e.clientX)));
              if (bar !== m.bar) move(i, bar);
            }}
            onPointerCancel={() => setDrag(null)}
            onDoubleClick={(e) => {
              e.stopPropagation();
              setEditing({ index: i });
            }}
            onKeyDown={(e) => {
              if (e.key === "Enter") {
                e.preventDefault();
                setEditing({ index: i });
              } else if (e.key === "ArrowUp" || e.key === "ArrowDown") {
                e.preventDefault();
                e.stopPropagation();
                const n = Math.min(MAX_BEATS, Math.max(1, m.numerator + (e.key === "ArrowUp" ? 1 : -1)));
                if (n !== m.numerator) set(i, n);
              } else if ((e.key === "ArrowLeft" || e.key === "ArrowRight") && i > 0) {
                e.preventDefault();
                e.stopPropagation();
                const bar = m.bar + (e.key === "ArrowRight" ? 1 : -1);
                if (bar >= 2) move(i, bar);
              } else if ((e.key === "Delete" || e.key === "Backspace") && i > 0) {
                e.preventDefault();
                e.stopPropagation();
                remove(i);
              }
            }}
          >
            {label}
          </button>
        );
      })}
      {editing && fieldBar && (
        <MeterField
          key={"index" in editing ? `i${editing.index}` : `b${editing.bar}`}
          x={timeOfBar(fieldBar) * pxPerSecond}
          text={fieldText ?? ""}
          label={"index" in editing ? t("Time signature, like 3/4") : t("New time signature at bar {bar}, like 3/4", { bar: String(fieldBar) })}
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

/** The signature typed in on the lane: Enter (or leaving it) applies, Escape cancels. */
function MeterField({ x, text, label, onCommit, onCancel }: { x: number; text: string; label: string; onCommit: (text: string) => void; onCancel: () => void }) {
  const input = useRef<HTMLInputElement>(null);
  const done = useRef(false);
  useEffect(() => {
    input.current?.focus();
    input.current?.select();
  }, []);
  return (
    <input
      ref={input}
      className="tempo-field meter-field"
      style={{ transform: `translateX(${x}px)` }}
      defaultValue={text}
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

/** Adds a time-signature change at the bar nearest the playhead (the lane's header button), with
    the beats the bars there already have, ready to edit. */
export function addMeterAtPlayhead(grid: Grid, onNotice: (message: string) => void) {
  const at = barAt(grid, beatAt(grid, transport.positionNow()));
  const bar = at.beatInBar > at.numerator / 2 ? at.bar + 1 : at.bar;
  if (bar <= 1) return onNotice(t("Move the playhead past bar 1 first: bar 1 has the song's own time signature."));
  send({ type: "timeSignature.add", bar, numerator: at.numerator }).then((r) => {
    if (!r.ok) onNotice(r.error);
  });
}
