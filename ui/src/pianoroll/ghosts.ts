import type { MidiClipState, TrackState } from "../bridge/protocol";
import { repeatedNotes } from "../arrange/repeats.ts";
import { beatAt, type Grid } from "../arrange/time.ts";

/** Another clip's note, in beats from this editor's beat 0. */
export type Ghost = { pitch: number; start: number; length: number };

/**
 * The notes other clips play while this one does, to write to: every MIDI clip of the song but the
 * drum kits' (their notes are drums, not pitches) and muted ones, as far as each clip plays them. By track colour.
 * `firstBeat` is the song's beat at this editor's beat 0; `from`/`to` the beats it can show.
 */
export function ghostNotes(tracks: readonly Pick<TrackState, "clips" | "colour" | "plugins">[], clipId: string, song: Grid, firstBeat: number, from: number, to: number) {
  const byColour = new Map<string, Ghost[]>();
  for (const track of tracks) {
    if (track.plugins?.[0]?.pads) continue;
    for (const clip of track.clips) {
      if (clip.kind !== "midi" || clip.id === clipId || clip.muted) continue;
      const first = beatAt(song, clip.start) - firstBeat, last = beatAt(song, clip.start + clip.length) - firstBeat;
      if (last <= from || first >= to) continue;
      const origin = beatAt(song, (clip as MidiClipState).start - clip.offset) - firstBeat;
      // One that repeats: `origin` is where its first pass starts.
      for (const n of clip.loop ? repeatedNotes(clip.notes, clip.loop, Math.max(first, from) - origin, Math.min(last, to) - origin) : clip.notes) {
        const start = Math.max(origin + n.start, first, from), end = Math.min(origin + n.start + n.length, last, to);
        if (end - start <= 1e-6) continue;
        if (!byColour.has(track.colour)) byColour.set(track.colour, []);
        byColour.get(track.colour)!.push({ pitch: n.pitch, start, length: end - start });
      }
    }
  }
  return [...byColour].map(([colour, notes]) => ({ colour, notes }));
}

/** All of them as one shape (thousands of notes cost one element). */
export const ghostPath = (notes: readonly Ghost[], pxPerBeat: number, row: number) =>
  notes
    .map((n) => {
      const width = Math.max(2, n.length * pxPerBeat - 1).toFixed(1);
      return `M${(n.start * pxPerBeat).toFixed(1)} ${(127 - n.pitch) * row + 1}h${width}v${row - 2}h-${width}z`;
    })
    .join("");
