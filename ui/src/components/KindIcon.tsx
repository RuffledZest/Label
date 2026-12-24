import type { TrackState } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import "./kindIcon.css";

type Sound = "folder" | "audio" | "keys" | "drums" | "vocal" | "bus";

/** What the track holds, at a glance: a wave, keys, pads, a microphone, or tracks running together. */
const SHAPES: Record<Sound, React.ReactNode> = {
  folder: <path d="M2 4.25h4l1.5 1.5H14v7H2z" />,
  audio: <path d="M2.5 7v2M5.25 4.5v7M8 2.5v11M10.75 5.5v5M13.5 7v2" />,
  keys: <path d="M2.5 3h11v10h-11zM6.2 3v5.5M9.8 3v5.5" />,
  drums: <path d="M2.75 2.75h4v4h-4zM9.25 2.75h4v4h-4zM2.75 9.25h4v4h-4zM9.25 9.25h4v4h-4z" />,
  vocal: <path d="M8 1.75a2.1 2.1 0 012.1 2.1v3.3a2.1 2.1 0 01-4.2 0v-3.3A2.1 2.1 0 018 1.75zM3.75 7a4.25 4.25 0 008.5 0M8 11.25v3" />,
  bus: <path d="M2 3.5h2.5L8.5 8H14M2 12.5h2.5L8.5 8M11.5 5.5L14 8l-2.5 2.5" />,
};

/** Shown where the text is read out. */
export const TRACK_SOUND_NAMES: Record<Sound, string> = { folder: "Folder", audio: "Track: audio", keys: "Track: instrument", drums: "Track: drums", vocal: "Track: vocal", bus: "Track: bus" };

export const trackSound = (track: Pick<TrackState, "kind" | "plugins">): Sound => {
  if (track.kind !== "instrument") return track.kind;
  // The instrument: an arpeggiator may come before it.
  return track.plugins.find((p) => !p.midi)?.type === "labelDrums" ? "drums" : "keys";
};

export function KindIcon({ track }: { track: TrackState }) {
  const sound = trackSound(track);
  return (
    <svg className="kind-icon" data-sound={sound} viewBox="0 0 16 16" role="img" aria-label={t(TRACK_SOUND_NAMES[sound])}>
      {SHAPES[sound]}
    </svg>
  );
}
