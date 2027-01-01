// "2 lyrics missing" on a vocal track, clicked: the notes the voice has no sound for, in their editor.

type Clip = { id: string; start: number; muted?: boolean; notes: { lyric?: string }[] };

/** The notes with one of those lyrics (`missing` has them as the engine reports them: trimmed). */
export function missingNotes(notes: Clip["notes"], missing: readonly string[]): number[] {
  const lacks = new Set(missing.map((l) => l.trim()));
  return notes.flatMap((n, i) => (n.lyric !== undefined && lacks.has(n.lyric.trim()) ? [i] : []));
}

/** The clips that have such notes, in time order. Muted clips aren't sung. */
export function clipsWithMissing(clips: readonly Clip[], missing: readonly string[]): string[] {
  return clips
    .filter((c) => !c.muted && missingNotes(c.notes, missing).length > 0)
    .sort((a, b) => a.start - b.start)
    .map((c) => c.id);
}

/** A voicebank's recordings that can't be used: how many, their names for a tooltip (the first few), and
    the lyrics they were for. */
export function silentSounds(unplayable: readonly { lyric: string; file: string }[], most = 6) {
  const files = [...new Set(unplayable.map((u) => u.file))];
  const names = files.slice(0, most).map((f) => f.slice(Math.max(f.lastIndexOf("/"), f.lastIndexOf("\\")) + 1));
  return {
    count: files.length,
    files: names.join(", ") + (files.length > most ? ", …" : ""),
    lyrics: [...new Set(unplayable.map((u) => u.lyric))],
  };
}

/** The clip after the one shown last, so each click goes on to the next. */
export const nextClip = (ids: readonly string[], last: string | null): string | undefined => ids[(ids.indexOf(last ?? "") + 1) % ids.length];

type Request = { clipId: string; missing: readonly string[] };
let last: string | null = null;
let waiting: Request | null = null;
const editors = new Set<() => void>();

/** Opens the next clip that has such notes; its editor selects them. */
export function showMissing(clips: readonly Clip[], missing: readonly string[], openClip: (clipId: string) => void) {
  const clipId = nextClip(clipsWithMissing(clips, missing), last);
  if (clipId === undefined) return;
  last = clipId;
  waiting = { clipId, missing };
  openClip(clipId);
  for (const look of editors) look(); // that clip's editor may be open already
}

/** For a clip's editor: calls `show` with the lyrics to look for, now if it was opened for that. */
export function onShowMissing(clipId: string, show: (missing: readonly string[]) => void): () => void {
  const look = () => {
    if (waiting?.clipId !== clipId) return;
    const { missing } = waiting;
    waiting = null;
    show(missing);
  };
  editors.add(look);
  look();
  return () => {
    editors.delete(look);
  };
}
