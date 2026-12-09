import type { Note } from "../bridge/protocol";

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
const isRest = (lyric: string) => {
  const t = lyric.trim().toLowerCase();
  return t === "r" || t === "rest";
};

/**
 * The song's words, one line per phrase, in time order across a track's clips. A line ends at a
 * rest note or a gap of at least `breakBeats`; only notes inside a clip's visible range count.
 * Japanese lines join their syllables ("さくら", a held syllable as "ー"); English ones join words
 * with spaces and leave out the "+" of a word's further syllables (the line is split the same way
 * when it is applied: Session's track.setLyricLine).
 */
export function lyricLines(clips: LyricClip[], secondsPerBeat: number, language: "ja" | "en", breakBeats = 1): LyricLine[] {
  const notes = clips.flatMap((clip) =>
    clip.notes
      .map((n, index) => ({
        clipId: clip.id,
        index,
        start: clip.start + n.start * secondsPerBeat - clip.offset,
        end: clip.start + (n.start + n.length) * secondsPerBeat - clip.offset,
        lyric: n.lyric?.trim() || "a",
      }))
      .filter((n) => n.start >= clip.start - 1e-9 && n.start < clip.start + clip.length - 1e-9),
  );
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
    if (isRest(n.lyric)) {
      flush();
      continue;
    }
    const last = current[current.length - 1];
    if (last && n.start - last.end >= breakBeats * secondsPerBeat - 1e-9) flush();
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
