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
