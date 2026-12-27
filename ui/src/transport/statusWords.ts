import type { ProjectState } from "../bridge/protocol";
import { t } from "../i18n/i18n";

/** What the user should know about what is going on now, or null. */
export function statusHint(p: Pick<ProjectState, "recording" | "loop" | "punch" | "range">, tapping: boolean): string | null {
  if (p.recording) {
    if (p.loop && p.range) return t("Recording a take each time round · Space stops");
    if (p.punch && p.range) return t("Recording only inside the range · Space stops");
    // Recording is how a song gets longer: the end doesn't stop it, looping or not.
    return p.loop
      ? t("Recording past the End until you press Space · For takes, first drag a range along the top of the ruler")
      : t("Recording past the End until you press Space");
  }
  return tapping ? t("Keep tapping in time with the music · Stop, and the tempo is set") : null;
}
