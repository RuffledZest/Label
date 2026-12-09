import type { Note, SoundEdit } from "../bridge/protocol";

/** The furthest an edit moves a sound's timing, in milliseconds (the engine clamps to the same). */
export const MAX_OFFSET_MS = 2000;

const clampMs = (ms: number) => Math.max(-MAX_OFFSET_MS, Math.min(MAX_OFFSET_MS, Math.round(ms * 10) / 10));

/** True if the edit changes nothing (every part automatic). */
export const isAutomatic = (e: SoundEdit | undefined) => !e || (!e.sound && !e.lead && !e.overlap);

/** The note's edits that apply: made for its current lyric. A note whose lyric changed since sings
    automatically, so its old edits are ignored (the engine does the same). */
export function editsOf(note: Note): SoundEdit[] {
  return note.sounds && (note.soundsFor ?? "").trim() === (note.lyric ?? "").trim() ? note.sounds : [];
}

/** The note with the edit of its k-th sound changed: `patch` merges into it (a part set to
    undefined, 0 or "" goes back to automatic), `null` makes the whole sound automatic. */
export function withSoundEdit(note: Note, k: number, patch: Partial<SoundEdit> | null): Note {
  const sounds = editsOf(note).map((e) => ({ ...e }));
  while (sounds.length <= k) sounds.push({});

  const merged: SoundEdit = patch === null ? {} : { ...sounds[k], ...patch };
  const tidy: SoundEdit = {};
  if (merged.sound?.trim()) tidy.sound = merged.sound.trim();
  if (merged.lead) tidy.lead = clampMs(merged.lead);
  if (merged.overlap) tidy.overlap = clampMs(merged.overlap);
  sounds[k] = tidy;

  while (sounds.length && isAutomatic(sounds[sounds.length - 1])) sounds.pop();

  const { sounds: _old, soundsFor: _for, ...rest } = note;
  return sounds.length ? { ...rest, sounds, soundsFor: (note.lyric ?? "").trim() } : rest;
}

/** The note without any sound edits (a new lyric starts from automatic). */
export function withoutSoundEdits(note: Note): Note {
  const { sounds: _old, soundsFor: _for, ...rest } = note;
  return rest;
}

/** The sound's own part of an alias ("a か" -> "か", "- さ" -> "さ", "かC4" stays). */
const core = (alias: string) => alias.trim().split(/\s+/).pop() ?? "";

/**
 * The picker's list: every sound the voice has that contains `query` (case doesn't matter), the
 * ones closest to the note first: the sound it sings now, then sounds sharing that sound's own
 * part ("a か", "- か", "か" for か), then ones containing the note's lyric, then the rest in the
 * voice's order. At most `limit`.
 */
export function rankSounds(all: string[], query: string, current: string, lyric: string, limit = 200): string[] {
  // A trailing space counts: "a " finds the joins from "a" ("a か"), not every alias with an "a".
  const q = query.trimStart().toLowerCase();
  const own = core(current);
  const typed = lyric.trim().toLowerCase();
  const tier = (alias: string) => {
    if (alias === current) return 0;
    if (own && core(alias) === own) return 1;
    if (own && alias.includes(own)) return 2;
    if (typed && alias.toLowerCase().includes(typed)) return 3;
    return 4;
  };
  return all
    .map((alias, index) => ({ alias, index, tier: tier(alias) }))
    .filter(({ alias }) => !q || alias.toLowerCase().includes(q))
    .sort((a, b) => a.tier - b.tier || a.index - b.index)
    .slice(0, limit)
    .map(({ alias }) => alias);
}

// ---- DiffSinger: a word's phonemes ---------------------------------------------------------

/** The note a DiffSinger word starts on, for any note of it (a "+" note continues the word before). */
export function wordStart(notes: Note[], index: number): number {
  const order = notes.map((_, i) => i).sort((a, b) => notes[a].start - notes[b].start);
  let at = order.indexOf(index);
  while (at > 0 && (notes[order[at]].lyric ?? "").startsWith("+")) at--;
  return order[Math.max(0, at)] ?? index;
}

/** A word's phonemes as last sung, in time order (they may be shown under several notes). */
export function spellingOf(sounds: { alias: string; begin: number; word?: number }[], word: number): string {
  return sounds
    .filter((s) => s.word === word)
    .sort((a, b) => a.begin - b.begin)
    .map((s) => s.alias)
    .join(" ");
}

/** The phonemes of a spelling the voice doesn't have (empty: every one is known). */
export function unknownPhonemes(spelling: string, known: string[]): string[] {
  const set = new Set(known);
  return [...new Set(spelling.trim().split(/\s+/).filter((p) => p && !set.has(p)))];
}

/** The notes with word `word` spelled by hand (`spelling`; "" or null: the voice's own spelling).
    Moved phonemes of that word's notes are reset, as the phonemes they moved may be gone. */
export function withSpelling(notes: Note[], word: number, spelling: string | null): Note[] {
  const clean = (spelling ?? "").trim().split(/\s+/).filter(Boolean).join(" ");
  const ofWord = new Set([word]);
  const order = notes.map((_, i) => i).sort((a, b) => notes[a].start - notes[b].start);
  for (let at = order.indexOf(word) + 1; at > 0 && at < order.length && (notes[order[at]].lyric ?? "").startsWith("+"); at++) ofWord.add(order[at]);

  return notes.map((n, i) => {
    if (!ofWord.has(i)) return n;
    let next = n;
    editsOf(n).forEach((e, k) => {
      if (e.lead) next = withSoundEdit(next, k, { lead: 0 });
    });
    return i === word ? withSoundEdit(next, 0, { sound: clean }) : next;
  });
}
