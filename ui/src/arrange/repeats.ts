import type { ClipLoop, ClipState, MidiClipState, Note } from "../bridge/protocol";
import { beatAt, clipBeats, secondsAt, type Grid } from "./time.ts";

/** Clips that repeat: where their passes are, and what plays in them. No React here:
    tests/ui/repeats.test.ts. */

type Pass = Pick<ClipLoop, "start" | "length">;

/** How far into its pass something starts (`phase` may be a whole number of passes away). */
export const phaseIn = (length: number, phase: number) => {
  const p = ((phase % length) + length) % length;
  return p > length - 1e-6 || p < 1e-6 ? 0 : p;
};

/** Where the passes that touch `from`..`to` begin, counted from the first pass's start. */
export function passesIn(length: number, from: number, to: number): number[] {
  const out: number[] = [];
  if (!(length > 1e-4)) return out;
  for (let k = Math.max(0, Math.floor(from / length + 1e-9)); k * length < to - 1e-9 && out.length < 20000; k++) out.push(k * length);
  return out;
}

/** A clip's notes as each pass plays them, cut at its edges. Beats from the first pass's start;
    only the passes that touch `from`..`to`. */
export function repeatedNotes<T extends Pick<Note, "start" | "length">>(notes: readonly T[], loop: Pass, from: number, to: number): T[] {
  const out: T[] = [];
  const inPass = notes.flatMap((n) => {
    const start = Math.max(0, n.start - loop.start), end = Math.min(loop.length, n.start + n.length - loop.start);
    return end - start > 1e-6 ? [{ ...n, start, length: end - start }] : [];
  });
  for (const at of passesIn(loop.length, from, to)) for (const n of inPass) out.push({ ...n, start: at + n.start });
  return out;
}

/** How long a clip gets when it's told to repeat: up to the next clip on its track, else to where
    the song's other clips end, else four times over. Null: no room before the next clip. */
export function repeatLength(clip: Pick<ClipState, "id" | "start" | "length">, onTrack: readonly Pick<ClipState, "id" | "start">[], songEnd: number): number | null {
  const end = clip.start + clip.length;
  const next = Math.min(...onTrack.filter((c) => c.id !== clip.id && c.start >= end - 1e-3).map((c) => c.start));
  if (Number.isFinite(next)) return next - end > 0.01 ? next - clip.start : null;
  return songEnd - end > 0.01 ? songEnd - clip.start : clip.length * 4;
}

/** Whether a clip can repeat (the engine says why when it can't; this is for what to offer). */
export const canRepeat = (clip: ClipState, vocal: boolean) =>
  clip.kind === "midi" ? !vocal && !clip.takes : clip.kind === "audio" && !clip.missing && clip.warp.length === 0;

/** A MIDI clip that repeats as the note editor shows it: its first whole pass, as a clip that plays
    once. `toPass` takes a time in any repeat to the same moment of that pass. */
export function editorPass(clip: MidiClipState, song: Grid): { clip: MidiClipState; toPass: (seconds: number) => number } {
  const loop = clip.loop;
  if (!loop) return { clip, toPass: (seconds) => seconds };
  const startBeat = beatAt(song, clip.start);
  const phase = phaseIn(loop.length, clipBeats(song, clip).startBeat);
  const from = startBeat - phase + (phase > 0 ? loop.length : 0);
  const start = secondsAt(song, from);
  return {
    clip: { ...clip, start, length: secondsAt(song, from + loop.length) - start, offset: start - secondsAt(song, from - loop.start) },
    toPass: (seconds) =>
      seconds < clip.start - 1e-6 || seconds >= clip.start + clip.length ? seconds : secondsAt(song, from + phaseIn(loop.length, beatAt(song, seconds) - from)),
  };
}
