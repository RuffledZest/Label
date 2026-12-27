import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";

export type SaveChoice = "save" | "discard" | "cancel";

/** Before the song goes with unsaved changes. For one that was never saved it says how many recordings
    Don't Save deletes: they are nowhere else. */
export function SaveChangesDialog({ name, untitled, recording, onChoose }: { name: string; untitled: boolean; recording: boolean; onChoose: (choice: SaveChoice) => void }) {
  const [recordings, setRecordings] = useState(0);
  useEffect(() => {
    if (untitled) send({ type: "project.recordings" }).then((r) => r.ok && setRecordings(r.count));
  }, [untitled, recording]);
  return (
    <Dialog
      title={t("Save changes to “{name}”?", { name })}
      onCancel={() => onChoose("cancel")}
      actions={[
        { label: t("Cancel"), onClick: () => onChoose("cancel") },
        { label: t("Don't Save"), kind: "danger", onClick: () => onChoose("discard") },
        { label: t("Save"), kind: "primary", onClick: () => onChoose("save") },
      ]}
    >
      <p>
        {recordings === 0
          ? t("Your changes will be lost if you don't save them.")
          : recordings === 1
            ? t("This song was never saved. Don't Save deletes it, with the recording in it.")
            : t("This song was never saved. Don't Save deletes it, with the {count} recordings in it.", { count: recordings })}
      </p>
    </Dialog>
  );
}
