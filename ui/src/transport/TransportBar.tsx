import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { ProjectState } from "../bridge/protocol";
import { formatBars, formatClock, type Grid } from "../arrange/time";
import { transport, useIsPlaying } from "../state/transport";
import { MasterMeter } from "./MasterMeter";
import "./transport.css";

type Props = {
  project: ProjectState;
  onCommand: (type: "project.import" | "project.save" | "edit.undo" | "edit.redo") => void;
};

export function TransportBar({ project, onCommand }: Props) {
  const playing = useIsPlaying();
  const grid: Grid = { bpm: project.bpm, timeSignature: project.timeSignature };

  return (
    <header className="transport-bar">
      <div className="song">
        <span className="song-name" title={project.path ?? "Not saved yet"}>
          {project.name}
        </span>
        {project.dirty && <span className="song-edited">Edited</span>}
      </div>

      <div className="transport-controls" role="group" aria-label="Transport">
        <IconButton
          label="Go to start (Home)"
          onClick={() => {
            transport.setLocal({ position: 0 });
            send({ type: "transport.seek", time: 0 });
          }}
        >
          <path d="M3 3v10M13 3L6 8l7 5z" />
        </IconButton>
        <IconButton
          label={playing ? "Stop (Space)" : "Play (Space)"}
          pressed={playing}
          className="play-button"
          onClick={() => send({ type: "transport.toggle" })}
        >
          {playing ? <rect x="4" y="4" width="8" height="8" rx="1" /> : <path d="M5 3l8 5-8 5z" />}
        </IconButton>
      </div>

      <Position grid={grid} />
      <Tempo bpm={project.bpm} />
      <span className="time-signature" title="Time signature">
        {project.timeSignature[0]}/{project.timeSignature[1]}
      </span>

      <MasterMeter />

      <div className="bar-actions">
        <IconButton
          label={project.canUndo ? `Undo ${project.undoName} (Ctrl+Z)` : "Nothing to undo"}
          disabled={!project.canUndo}
          onClick={() => onCommand("edit.undo")}
        >
          <path d="M6 4L3 7l3 3M3 7h6.5a3.5 3.5 0 010 7H7" />
        </IconButton>
        <IconButton
          label={project.canRedo ? `Redo ${project.redoName} (Ctrl+Shift+Z)` : "Nothing to redo"}
          disabled={!project.canRedo}
          onClick={() => onCommand("edit.redo")}
        >
          <path d="M10 4l3 3-3 3M13 7H6.5a3.5 3.5 0 000 7H9" />
        </IconButton>
        <button type="button" className="text-button" onClick={() => onCommand("project.import")} title="Import audio (Ctrl+I)">
          Import
        </button>
        <button type="button" className="text-button" onClick={() => onCommand("project.save")} title="Save (Ctrl+S)">
          Save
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
  }, [grid.bpm, grid.timeSignature[0], grid.timeSignature[1]]);

  return (
    <div className="position" aria-label="Playhead position">
      <span className="position-bars" ref={barsRef} />
      <span className="position-clock" ref={clockRef} />
    </div>
  );
}

function Tempo({ bpm }: { bpm: number }) {
  const [draft, setDraft] = useState<string | null>(null);
  const shown = draft ?? (Math.round(bpm * 100) / 100).toString();

  const commit = () => {
    if (draft === null) return;
    const value = Number(draft);
    setDraft(null);
    if (Number.isFinite(value) && value >= 20 && value <= 999 && value !== bpm) send({ type: "tempo.set", bpm: value });
  };

  return (
    <label className="tempo" title="Tempo (20–999 BPM)">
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
            send({ type: "tempo.set", bpm: next });
          }
        }}
      />
      <span>BPM</span>
    </label>
  );
}
