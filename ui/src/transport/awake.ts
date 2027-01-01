import type { AwakeReason } from "../bridge/protocol";
import { t } from "../i18n/i18n.ts";

/** Why a heavy track plays live, and what would let it rest, for the load panel. */
export function awakeWords(why: AwakeReason): string {
  switch (why) {
    case "off":
      return t("Kept sounds are off in Settings, Editing");
    case "never":
      return t("It can't rest. Freeze it to save time");
    case "live":
      return t("You had it play live. Rest Now is in its right-click menu");
    case "armed":
      return t("Armed for recording");
    case "selected":
      return t("Selected, so ready to be played. Select another track");
    case "automation":
      return t("Set to write automation. Set it to Read");
    case "window":
      return t("A plugin window of it is open");
    case "crashed":
      return t("A plugin on it crashed");
    case "unsaved":
      return t("Rests once the song is saved");
    case "uneven":
      return t("It sounds different each time. Rest Now has it rest anyway");
    case "playing":
      return t("Rests once the song is stopped");
    case "sounding":
      return t("Rests at its next silent moment");
    case "soon":
      return t("About to rest");
  }
}
