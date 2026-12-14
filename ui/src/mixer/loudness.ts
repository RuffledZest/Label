import type { Loudness } from "../bridge/protocol";

export const EMPTY_LOUDNESS: Loudness = { momentary: null, shortTerm: null, integrated: null, truePeak: null };

const lufs = (v: number | null) => (v === null ? "–" : v.toFixed(1));

/** Text for each reading, so the readout re-renders only when a shown number changes. */
export function loudnessText(l: Loudness): { measured: boolean; momentary: string; shortTerm: string; integrated: string; truePeak: string; over: boolean } {
  return {
    measured: l.measured !== false,
    momentary: lufs(l.momentary),
    shortTerm: lufs(l.shortTerm),
    integrated: lufs(l.integrated),
    truePeak: lufs(l.truePeak),
    // Over -1 dBTP: most streaming services ask for at least that much headroom.
    over: l.truePeak !== null && l.truePeak > -1,
  };
}
