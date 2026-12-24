import type { DawProjectLeftOut } from "../bridge/protocol";
import { t } from "../i18n/i18n";

/** What each thing a DAWproject file can't carry means for the song. */
export const dawProjectLeftOut: Record<DawProjectLeftOut, string> = {
  plugins: "Instruments and effects don't go along. For their sound, export stems too (File → Export…).",
  voices: "Vocal tracks go as notes, without their voice and lyrics.",
  pitch: "Audio clips' pitch changes don't go along: they play at their recorded pitch.",
  trim: "Input trim and phase aren't in it.",
  missing: "Clips whose file is missing were left out.",
};

/** What to say once the file is written, a line each. */
export const dawProjectNotice = (path: string, leftOut: DawProjectLeftOut[]) =>
  [t("Saved {path}", { path }), ...leftOut.map((what) => t(dawProjectLeftOut[what]))];
