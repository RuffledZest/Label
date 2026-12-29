import { useRef, useState } from "react";
import type { Gesture } from "../bridge/protocol";
import { atOnce } from "./gesture";
import { angleAt, arcPath, fillOf, turned } from "./rangeFill";
import "./controls.css";

/**
 * A rotary knob with its value beside it. Drag up or right to turn it up (Shift: finer),
 * double-click for its normal value. Underneath is a range input, for the arrow keys and screen
 * readers; `input` goes onto it (a MIDI control's link).
 */
export function Knob({ label, value, min, max, reset, origin = reset, step, format, onChange, input }: {
  label: string;
  value: number;
  min: number;
  max: number;
  /** Its normal value: what a double-click sets. */
  reset: number;
  /** Where its arc starts, if not at its normal value. */
  origin?: number;
  /** It goes in steps of this (else smoothly). */
  step?: number;
  format: (value: number) => string;
  onChange: (value: number, gesture: Gesture) => void;
  input?: React.InputHTMLAttributes<HTMLInputElement>;
}) {
  const [dragging, setDragging] = useState<number | null>(null);
  const drag = useRef<{ pointer: number; x: number; y: number; value: number } | null>(null);
  const stepped = (v: number) => (step ? Math.round(v / step) * step : v);
  const shown = dragging ?? value;
  const [from, to] = fillOf(shown, min, max, origin);
  const [, place] = fillOf(shown, min, max);

  const finish = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    drag.current = null;
    setDragging(null);
    onChange(stepped(d.value), "end");
  };

  return (
    <div className="knob" data-turning={dragging !== null || undefined}>
      <div
        className="knob-dial"
        onPointerDown={(e) => {
          if (e.button !== 0) return;
          e.currentTarget.setPointerCapture(e.pointerId);
          drag.current = { pointer: e.pointerId, x: e.clientX, y: e.clientY, value: shown };
          setDragging(shown);
          onChange(shown, "start");
        }}
        onPointerMove={(e) => {
          const d = drag.current;
          if (d?.pointer !== e.pointerId) return;
          const pixels = e.clientX - d.x - (e.clientY - d.y);
          if (!pixels) return;
          d.value = turned(d.value, pixels, min, max, e.shiftKey);
          d.x = e.clientX;
          d.y = e.clientY;
          setDragging(stepped(d.value));
          onChange(stepped(d.value), "update");
        }}
        onPointerUp={finish}
        onPointerCancel={finish}
        onDoubleClick={() => atOnce((g) => onChange(reset, g))}
      >
        <svg viewBox="0 0 32 32" aria-hidden="true">
          <path className="knob-track" d={arcPath(0, 1, 13)} />
          <path className="knob-arc" d={arcPath(from, to, 13)} />
          <circle className="knob-body" cx="16" cy="16" r="9.5" />
          <path className="knob-pointer" d="M16 8v5" transform={`rotate(${angleAt(place)} 16 16)`} />
        </svg>
        <input
          type="range"
          {...input}
          aria-label={label}
          aria-valuetext={format(shown)}
          min={min}
          max={max}
          step={step ?? (max - min) / 200}
          value={shown}
          // A press turns the knob (above); it doesn't jump to where the pointer is, as a slider's does.
          onMouseDown={(e) => {
            e.preventDefault();
            e.currentTarget.focus({ focusVisible: false } as FocusOptions);
          }}
          onChange={(e) => onChange(Number(e.target.value), "update")}
        />
      </div>
      <span className="knob-value">{format(shown)}</span>
    </div>
  );
}
