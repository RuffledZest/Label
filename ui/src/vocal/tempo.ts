// Beats and seconds with tempo changes, for the Label Vocal plugin's editor (M7 step 4).
//
// The editor's grid is in beats; what the engine rendered (the pitch line and waveform, the
// playhead) is in seconds. In Label a song has one tempo; the plugin follows its host's tempo map
// as it heard it (engine/vocal/core/TempoMap.h, the same maths), sent as flat [beat, bpm, ...].

export type TempoChanges = number[];

type Segment = { beat: number; bpm: number; seconds: number };

/** The changes as segments, each with the time it starts. Invalid pairs are skipped; the first
    tempo holds from beat 0 (and before), 120 bpm if there is none. */
function segments(flat: TempoChanges): Segment[] {
  const pairs: { beat: number; bpm: number }[] = [];
  for (let i = 0; i + 1 < flat.length; i += 2) {
    const beat = flat[i];
    const bpm = flat[i + 1];
    if (Number.isFinite(beat) && Number.isFinite(bpm) && bpm > 0) pairs.push({ beat, bpm });
  }
  pairs.sort((a, b) => a.beat - b.beat);

  const out: Segment[] = [{ beat: 0, bpm: pairs[0]?.bpm ?? 120, seconds: 0 }];
  for (const p of pairs.slice(1)) {
    if (p.beat <= 0) {
      out[0].bpm = p.bpm;
      continue;
    }
    const last = out[out.length - 1];
    out.push({ beat: p.beat, bpm: p.bpm, seconds: last.seconds + ((p.beat - last.beat) * 60) / last.bpm });
  }
  return out;
}

export type TempoMap = {
  secondsAt(beat: number): number;
  beatAt(seconds: number): number;
  /** The tempo at a beat. */
  bpmAt(beat: number): number;
};

export function tempoMap(flat: TempoChanges): TempoMap {
  const s = segments(flat);
  const byBeat = (beat: number) => {
    let i = 0;
    while (i + 1 < s.length && s[i + 1].beat <= beat) i++;
    return s[i];
  };
  const bySeconds = (seconds: number) => {
    let i = 0;
    while (i + 1 < s.length && s[i + 1].seconds <= seconds) i++;
    return s[i];
  };
  return {
    secondsAt(beat) {
      const g = byBeat(beat);
      return g.seconds + ((beat - g.beat) * 60) / g.bpm;
    },
    beatAt(seconds) {
      const g = bySeconds(seconds);
      return g.beat + ((seconds - g.seconds) * g.bpm) / 60;
    },
    bpmAt(beat) {
      return byBeat(beat).bpm;
    },
  };
}
