import { t } from "../i18n/i18n";
import { stepTempo, TEMPO_MULTIPLES } from "./tempoMultiples";
import { formatDetected } from "./TempoOffer";

/** ÷2, ×2, ×2/3 and ×3/2 for a tempo (`value`), each off when its result leaves min to max BPM,
 *  all off while there's no tempo (null: the field is empty or not a number). */
export function TempoSteps({ value, min, max, onStep }: { value: number | null; min: number; max: number; onStep: (bpm: number) => void }) {
  return (
    <span className="tempo-steps" role="group" aria-label={t("Step the tempo")}>
      {TEMPO_MULTIPLES.map((m) => {
        const next = value === null ? null : stepTempo(value, m.factor, min, max);
        return (
          <button
            key={m.label}
            type="button"
            className="tempo-step"
            disabled={next === null}
            aria-label={next === null ? m.label : `${m.label}: ${formatDetected(next)} BPM`}
            title={next === null ? (value === null ? m.label : t("{step}: outside {min}–{max} BPM", { step: m.label, min, max })) : `${t(m.name)}: ${formatDetected(next)} BPM`}
            onClick={() => next !== null && onStep(next)}
          >
            {m.label}
          </button>
        );
      })}
    </span>
  );
}
