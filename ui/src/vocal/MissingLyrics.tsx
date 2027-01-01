import { t } from "../i18n/i18n";
import type { MidiClipState, VocalState } from "../bridge/protocol";
import { clipsWithMissing, showMissing, silentSounds } from "./findMissing";

export type FindNotes = { clips: MidiClipState[]; onOpenClip: (clipId: string) => void };

/** "2 sounds silent" on a UTAU track: recordings its voicebank lists but that can't be used. Shown in
    place of "lyrics missing", which its tooltip then includes: the header has room for one. */
export function SilentSounds({ unplayable, missing, whyMissing, find }: {
  unplayable: VocalState["unplayable"];
  missing: string[];
  whyMissing: string;
  find?: FindNotes;
}) {
  const { count, files, lyrics } = silentSounds(unplayable);
  const why = t("These recordings of the voicebank are missing or can't be read, so they are silent: {files}", { files });
  return (
    <MissingLyrics
      missing={[...lyrics, ...missing]}
      text={t(count > 1 ? "{count} sounds silent" : "1 sound silent", { count })}
      why={missing.length > 0 ? `${why}\n${whyMissing}` : why}
      find={find}
    />
  );
}

/** "2 lyrics missing" on a vocal track. With `find`, a click shows the notes that have them. */
export function MissingLyrics({ missing, why, find, text = t(missing.length > 1 ? "{count} lyrics missing" : "1 lyric missing", { count: missing.length }) }: {
  missing: string[];
  why: string;
  find?: FindNotes;
  text?: string;
}) {
  if (!find || clipsWithMissing(find.clips, missing).length === 0)
    return <span className="track-voice-status" data-warning="true" title={why}>{text}</span>;

  return (
    <button type="button" className="track-voice-status" data-warning="true" title={`${why}\n${t("Click to show the notes")}`} onClick={() => showMissing(find.clips, missing, find.onOpenClip)}>
      {text}
    </button>
  );
}
