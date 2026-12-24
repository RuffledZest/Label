import { useRef } from "react";
import type { Gesture, PluginParam } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { dragged, envelopePath, type EnvelopeParams, handles, HEIGHT, type Stage, WIDTH } from "./envelope";
import "./synth.css";

export type Set = (param: PluginParam, value: number, gesture: Gesture) => void;

/** An envelope's shape, with a handle on each stage: attack, decay and release sideways, sustain up
    and down. Its knobs have the same values, for the keyboard and exact numbers. */
export function Envelope({ label, params, off, width = WIDTH, onSet }: { label: string; params: EnvelopeParams; off?: boolean; /** Of the drawing. */ width?: number; onSet: Set }) {
  const drag = useRef<{ stage: Stage; pointer: number; x: number; y: number; from: number; value: number } | null>(null);
  const path = envelopePath(params, width);

  const move = (e: React.PointerEvent<SVGSVGElement>) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    const box = e.currentTarget.getBoundingClientRect();
    d.value = dragged(params[d.stage], d.stage, d.from, ((e.clientX - d.x) * width) / box.width, ((e.clientY - d.y) * HEIGHT) / box.height, width);
    onSet(params[d.stage], d.value, "update");
  };
  const finish = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    drag.current = null;
    onSet(params[d.stage], d.value, "end");
  };

  return (
    <svg className="synth-envelope" data-off={off || undefined} viewBox={`0 0 ${width} ${HEIGHT}`} preserveAspectRatio="none" role="img" aria-label={label}
      onPointerMove={move} onPointerUp={finish} onPointerCancel={finish}>
      <path className="synth-envelope-fill" d={`${path}L0 ${HEIGHT - 5}Z`} />
      <path className="synth-envelope-line" d={path} />
      {handles(params, width).map(({ stage, at }) => (
        <g key={stage} className="synth-handle" data-stage={stage}
          onPointerDown={(e) => {
            if (e.button !== 0) return;
            e.preventDefault();
            e.currentTarget.ownerSVGElement!.setPointerCapture(e.pointerId);
            const from = params[stage].value;
            drag.current = { stage, pointer: e.pointerId, x: e.clientX, y: e.clientY, from, value: from };
            onSet(params[stage], from, "start");
          }}>
          <title>{t({ attack: "Attack", decay: "Decay", sustain: "Sustain", release: "Release" }[stage])}</title>
          <circle className="synth-handle-area" cx={at.x} cy={at.y} r="9" />
          <circle className="synth-handle-dot" cx={at.x} cy={at.y} r="3" />
        </g>
      ))}
    </svg>
  );
}
