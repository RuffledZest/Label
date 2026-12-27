import type { ProjectState } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { useTapping } from "../state/useTappedBpm";
import { statusHint } from "./statusWords";

/** The words at the right of the status bar: what is going on now and how to end it, else the timeline's
    main keys. */
export function StatusHint({ project }: { project: Pick<ProjectState, "recording" | "loop" | "punch" | "range"> }) {
  const doing = statusHint(project, useTapping());
  return doing ? (
    <span className="status-doing" role="status" data-recording={project.recording}>{doing}</span>
  ) : (
    <span className="status-hint">{t("Space play · Ctrl/Shift-click or drag to select · S split · Ctrl+D duplicate · Z whole song · Alt free move")}</span>
  );
}
