// Loudness targets for exports and what a measured export means for them.
// Values: integrated loudness in LUFS (ITU-R BS.1770 / EBU R128), true peak in dBTP.

import { t } from "../i18n/i18n.ts";

export type LoudnessTarget = { id: string; label: string; lufs: number; where: string };

/** Normalising choices in the Export dialog. Every one keeps the true peak at or under -1 dBTP. */
export const TARGETS: LoudnessTarget[] = [
  { id: "streaming", label: "Streaming, −14 LUFS", lufs: -14, where: "Spotify, YouTube, Tidal, Amazon Music" },
  { id: "apple", label: "Apple Music, −16 LUFS", lufs: -16, where: "Apple Music and podcasts" },
  { id: "broadcast", label: "Broadcast, −23 LUFS", lufs: -23, where: "TV and radio (EBU R128)" },
];

/** The ceiling the normalising keeps peaks under, and what streaming services ask for. */
export const TRUE_PEAK_CEILING = -1;

export const formatLufs = (v: number | null) => (v === null ? "—" : `${v < 0 ? "−" : ""}${Math.abs(v).toFixed(1)}`);

/**
 * One line about how streaming services will play this: they turn louder songs down to
 * about -14 LUFS (they don't turn quieter ones up much), and peaks over -1 dBTP can distort
 * once the song is encoded to AAC/MP3/Ogg.
 */
export function advice(lufs: number | null, truePeak: number | null): string[] {
  if (lufs === null) return [t("It's silent, so there's nothing to measure.")];
  const notes: string[] = [];
  const over = lufs - -14;
  if (over > 0.5) notes.push(t("Spotify and YouTube will turn it down by about {db} dB to match other songs.", { db: over.toFixed(1) }));
  else if (over < -0.5) notes.push(t("It will play about {db} dB quieter than most songs on Spotify and YouTube.", { db: (-over).toFixed(1) }));
  else notes.push(t("It's at the loudness Spotify and YouTube play songs at."));
  if (truePeak !== null && truePeak > TRUE_PEAK_CEILING)
    notes.push(t("Its peaks reach {peak} dBTP: above −1, they may distort once services convert it. Normalising keeps them under.", { peak: formatLufs(truePeak) }));
  return notes;
}
