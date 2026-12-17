import { stepTempo, TEMPO_MULTIPLES } from "./tempoMultiples";
import { formatDetected } from "./TempoOffer";

/** ÷2, ×2, ×2/3 and ×3/2 for a tempo (`value`), each off when its result leaves min to max BPM. */
export function TempoSteps({ value, min, max, onStep }: { value: number; min: number; max: number; onStep: (bpm: number) => void }) {
  return (
    <span className="tempo-steps" role="group" aria-label="Step the tempo">
      {TEMPO_MULTIPLES.map((m) => {
        const next = stepTempo(value, m.factor, min, max);
        return (
          <button
            key={m.label}
            type="button"
            className="tempo-step"
            disabled={next === null}
            aria-label={`${m.name} ${formatDetected(value)} BPM`}
            title={next === null ? `${m.label}: outside ${min}–${max} BPM` : `${m.label}: ${formatDetected(next)} BPM`}
            onClick={() => next !== null && onStep(next)}
          >
            {m.label}
          </button>
        );
      })}
    </span>
  );
}
