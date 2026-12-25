import type { Note } from "../bridge/protocol";
import { beatAt, clipBeats, type Grid } from "../arrange/time.ts";

/** A clip as the Lyrics panel reads it: where it sits (seconds) and its notes (beats from its content start). */
export type LyricClip = { id: string; start: number; length: number; offset: number; notes: Note[] };

/** One line of the Lyrics panel: a phrase's notes (possibly across clips) and its words. */
export type LyricLine = {
  notes: { clipId: string; index: number }[];
  /** Timeline seconds of its first note, and where its last ends. */
  start: number;
  end: number;
  text: string;
};

/** A lyric that holds the syllable before ("+", "-", "ー") or is a rest. */
const isHold = (lyric: string) => ["+", "-", "ー"].includes(lyric.trim());
/** A breath, as the engine reads it (vocal/utau/Kana.h isBreath). */
export const isBreath = (lyric: string) => {
  const t = lyric.trim();
  return t.toLowerCase() === "br" || ["AP", "息", "吸", "ブレス"].includes(t);
};
const isRest = (lyric: string) => {
  const t = lyric.trim().toLowerCase();
  return t === "r" || t === "rest";
};

/**
 * The song's words, one line per phrase, in time order across a track's clips. A line ends at a
 * rest note, a breath or a gap of at least `breakBeats`; only notes inside a clip's visible range count.
 * `timing` is the song's tempo map, or one tempo as seconds per beat.
 * Japanese lines join their syllables ("さくら", a held syllable as "ー"); English ones join words
 * with spaces and leave out the "+" of a word's further syllables (the line is split the same way
 * when it is applied: Session's track.setLyricLine).
 */
export function lyricLines(clips: LyricClip[], timing: Grid | number, language: "ja" | "en", breakBeats = 1): LyricLine[] {
  // One tempo in seconds per beat is a grid of 60 / secondsPerBeat quarter notes per minute.
  const grid: Grid = typeof timing === "number" ? { bpm: 60 / timing, timeSignature: [4, 4] } : timing;
  const notes = clips.flatMap((clip) => {
    const inClip = clipBeats(grid, clip);
    return clip.notes
      .map((n, index) => ({
        clipId: clip.id,
        index,
        start: clip.start + inClip.toSeconds(n.start),
        end: clip.start + inClip.toSeconds(n.start + n.length),
        lyric: n.lyric?.trim() || "a",
      }))
      .filter((n) => n.start >= clip.start - 1e-9 && n.start < clip.start + clip.length - 1e-9);
  });
  notes.sort((a, b) => a.start - b.start);

  const lines: LyricLine[] = [];
  let current: typeof notes = [];
  const flush = () => {
    if (current.length)
      lines.push({
        notes: current.map(({ clipId, index }) => ({ clipId, index })),
        start: current[0].start,
        end: Math.max(...current.map((n) => n.end)),
        text: lineText(current.map((n) => n.lyric), language),
      });
    current = [];
  };

  for (const n of notes) {
    if (isRest(n.lyric) || isBreath(n.lyric)) {
      flush();
      continue;
    }
    const last = current[current.length - 1];
    if (last && beatAt(grid, n.start) - beatAt(grid, last.end) >= breakBeats - 1e-9) flush();
    current.push(n);
  }
  flush();
  return lines;
}

/** A phrase's lyrics as one line of text (see lyricLines). */
export function lineText(lyrics: string[], language: "ja" | "en"): string {
  if (language === "en") return lyrics.filter((l) => !isHold(l)).join(" ");
  // Romaji or other words between kana get spaces, so they don't run into each other.
  let text = "";
  for (const l of lyrics) {
    const word = isHold(l) ? "ー" : l;
    const latin = /^[a-z]/i.test(word);
    text += latin && text && !/\s$/.test(text) ? ` ${word}` : word;
  }
  return text;
}
