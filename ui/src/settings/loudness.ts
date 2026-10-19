// Loudness targets for exports and what a measured export means for them.
// Values: integrated loudness in LUFS (ITU-R BS.1770 / EBU R128), true peak in dBTP.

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
  if (lufs === null) return ["It's silent, so there's nothing to measure."];
  const notes: string[] = [];
  const over = lufs - -14;
  if (over > 0.5) notes.push(`Spotify and YouTube will turn it down by about ${over.toFixed(1)} dB to match other songs.`);
  else if (over < -0.5) notes.push(`It will play about ${(-over).toFixed(1)} dB quieter than most songs on Spotify and YouTube.`);
  else notes.push("It's at the loudness Spotify and YouTube play songs at.");
  if (truePeak !== null && truePeak > TRUE_PEAK_CEILING)
    notes.push(`Its peaks reach ${formatLufs(truePeak)} dBTP: above −1, they may distort once services convert it. Normalising keeps them under.`);
  return notes;
}
