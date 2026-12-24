import { t } from "../i18n/i18n";
import type { MidiClipState } from "../bridge/protocol";
import { clipsWithMissing, showMissing } from "./findMissing";

export type FindNotes = { clips: MidiClipState[]; onOpenClip: (clipId: string) => void };

/** "2 lyrics missing" on a vocal track. With `find`, a click shows the notes that have them. */
export function MissingLyrics({ missing, why, find }: { missing: string[]; why: string; find?: FindNotes }) {
  const text = t(missing.length > 1 ? "{count} lyrics missing" : "1 lyric missing", { count: missing.length });
  if (!find || clipsWithMissing(find.clips, missing).length === 0)
    return <span className="track-voice-status" data-warning="true" title={why}>{text}</span>;

  return (
    <button type="button" className="track-voice-status" data-warning="true" title={`${why}\n${t("Click to show the notes")}`} onClick={() => showMissing(find.clips, missing, find.onOpenClip)}>
      {text}
    </button>
  );
}
