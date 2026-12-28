import type { ProjectState } from "../bridge/protocol";
import { stepText } from "../i18n/engineText";
import { t } from "../i18n/i18n";
import { commandById, type CommandId } from "./keymap";

type Song = Pick<ProjectState, "loop" | "metronome" | "history"> & { tracks: readonly { id: string; name: string; mute: boolean; solo: boolean }[] };

/** What a key is about to do, said as done: read before it acts, so a switch says where it goes. */
export function keyWords(id: CommandId, song: Song | null, currentTrack: string | null): string {
  const track = song?.tracks.find((x) => x.id === currentTrack);
  switch (id) {
    case "toggleLoop":
      return song?.loop ? t("Loop off") : t("Loop on");
    case "toggleMetronome":
      return song?.metronome ? t("Metronome off") : t("Metronome on");
    case "muteTrack":
      if (track) return track.mute ? t("{track}: unmuted", { track: track.name }) : t("{track}: muted", { track: track.name });
      break;
    case "soloTrack":
      if (track) return track.solo ? t("{track}: solo off", { track: track.name }) : t("{track}: solo on", { track: track.name });
      break;
    case "undo":
    case "redo": {
      const step = id === "undo" ? song?.history.undo.at(-1) : song?.history.redo[0];
      if (!step) return id === "undo" ? t("Nothing to undo") : t("Nothing to redo");
      return id === "undo" ? t("Undid: {step}", { step: stepText(step) }) : t("Redid: {step}", { step: stepText(step) });
    }
    case "save": return t("Saved");
    case "split": return t("Clips split");
    case "cut": return t("Clips cut");
    case "copy": return t("Clips copied");
    case "paste": return t("Pasted");
    case "duplicate": return t("Clips duplicated");
    case "joinClips": return t("Clips joined");
    case "deleteClip": return t("Clips deleted");
    case "notesCopy": return t("Notes copied");
    case "notesCut": return t("Notes cut");
    case "notesPaste": return t("Notes pasted");
    case "notesDuplicate": return t("Notes duplicated");
    case "notesDelete": return t("Notes deleted");
    case "notesSplit": return t("Notes split");
    case "notesJoin": return t("Notes joined");
    case "notesQuantize": return t("Notes quantized");
    case "toolNotes": return t("Notes tool");
    case "toolPitch": return t("Pitch pen");
  }
  return t(commandById(id).label);
}
