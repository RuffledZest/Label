// The voices a vocal clip can sing with (ClipVoiceMenu). No React here, so tests/ui can run it.
import { t } from "../i18n/i18n.ts";
import type { DiffSingerVoice, KnownVoice, MidiClipState, TrackState, UtauVoice } from "../bridge/protocol";

export type Voice = UtauVoice | DiffSingerVoice;

/** A voice's name, with the colour it sings in if it has several: "Rei (Soft)". */
export function sungName(voice: Voice): string {
  const colour = voice.kind === "diffsinger" ? voice.colours?.find((c) => c.speaker === voice.colour) : undefined;
  return colour ? `${voice.name} (${colour.name})` : voice.name;
}

/** The menu's list of a voice's colours, the one it sings in ticked; empty for a voice with one. */
export function colourChoices(voice: Voice | null | undefined) {
  if (!voice || voice.error || voice.kind !== "diffsinger" || !voice.colours || voice.colours.length < 2) return [];
  return voice.colours.map((c) => ({ speaker: c.speaker, label: t("Colour: {name}", { name: c.name }), checked: c.speaker === voice.colour }));
}

/** Every voice the song already sings with (tracks' voices and clips' own), once each, by name;
    voices that can't load are left out. */
export function songVoices(tracks: Pick<TrackState, "vocal" | "clips">[]): Voice[] {
  const found = new Map<string, Voice>();
  const add = (voice: Voice | null | undefined) => {
    if (voice && !voice.error && !found.has(voice.path)) found.set(voice.path, voice);
  };
  for (const track of tracks) {
    add(track.vocal?.voice);
    for (const clip of track.clips) if (clip.kind === "midi") add(clip.voice);
  }
  return [...found.values()].sort((a, b) => a.name.localeCompare(b.name));
}

/** What to say after a voice was chosen: why not, where it was installed, or that the song's others were found with it. */
export function voiceNotice(r: { ok: false; error: string } | { ok: true; also?: number; name?: string; installed?: string }): string | null {
  if (!r.ok) return r.error;
  if (r.installed && !r.also) return t("{name} is installed in {folder}.", { name: r.name ?? "", folder: r.installed });
  if (!r.also) return null;
  return r.also === 1 ? t("Label found this song's moved voices: 1 more track or clip sings again.") : t("Label found this song's moved voices: {count} more tracks and clips sing again.", { count: r.also });
}

/** The menu's choices: the track's voice, the song's other voices, and any other folder. */
export function voiceChoices(clip: Pick<MidiClipState, "voice">, trackVoice: Voice | null, voices: Voice[]) {
  const others = voices.filter((v) => v.path !== trackVoice?.path);
  return {
    trackVoice: { label: trackVoice ? t("Track's voice: {name}", { name: sungName(trackVoice) }) : t("Track's voice"), checked: !clip.voice },
    others: others.map((v) => ({
      voice: v,
      label: v.kind === "diffsinger" ? `${v.name} (DiffSinger)` : v.name,
      checked: clip.voice?.path === v.path,
    })),
  };
}

/** Voices used before, as a menu lists them: the one sung now ticked, two of one name told apart by
    the folder they're in. `except`: paths already listed above them. */
export function knownChoices(known: KnownVoice[], current: string | undefined, except: string[] = []) {
  const listed = known.filter((v) => !except.includes(v.path));
  const folderOf = (path: string) => path.split(/[\\/]/).filter(Boolean).at(-2) ?? "";
  return listed.map((voice) => {
    const twins = listed.some((v) => v !== voice && v.name === voice.name && v.kind === voice.kind);
    const notes = [voice.kind === "diffsinger" ? "DiffSinger" : "", twins ? folderOf(voice.path) : ""].filter(Boolean);
    return { voice, label: notes.length ? `${voice.name} (${notes.join(", ")})` : voice.name, checked: voice.path === current };
  });
}
