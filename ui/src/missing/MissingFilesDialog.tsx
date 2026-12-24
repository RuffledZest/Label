import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { MissingFile } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";
import "./missing.css";

/** The song's missing audio files, and two ways to bring them back: look in a folder for all of them
    by name, or point to one (it may have another name now). What's found is copied into the song. */
export function MissingFilesDialog({ onClose, onNotice }: { onClose: () => void; onNotice: (message: string) => void }) {
  const [files, setFiles] = useState<MissingFile[] | null>(null);
  const [looking, setLooking] = useState(false);
  const [said, setSaid] = useState("");

  useEffect(() => {
    send({ type: "project.missingFiles" }).then((r) => (r.ok ? setFiles(r.files) : setSaid(r.error)));
  }, []);

  const now = (left: MissingFile[] | undefined) => {
    if (!left) return; // cancelled
    setFiles(left);
    if (left.length > 0) return;
    onNotice(t("The song has all its audio files again."));
    onClose();
  };

  const look = async () => {
    setLooking(true);
    setSaid("");
    const r = await send({ type: "project.findMissingFiles" });
    setLooking(false);
    if (!r.ok) return setSaid(r.error);
    if (r.files?.length) setSaid([r.found ? t("Found: {n}. Still missing: {left}.", { n: r.found, left: r.files.length }) : t("None of them were in that folder."), ...(r.warnings ?? [])].join(" "));
    now(r.files);
  };

  const choose = async (path: string) => {
    setSaid("");
    const r = await send({ type: "project.replaceMissingFile", path });
    if (!r.ok) return setSaid(r.error);
    now(r.files);
  };

  return (
    <Dialog
      title={t("Missing audio files")}
      className="missing-files"
      onCancel={onClose}
      actions={[
        { label: t("Close"), onClick: onClose },
        { label: looking ? t("Looking…") : t("Look in a Folder…"), kind: "primary", disabled: looking || !files?.length, onClick: () => void look() },
      ]}
    >
      <p>{t("These files were moved, renamed or deleted, so their clips are silent. Choose a folder and Label looks for them in it, and copies them back into the song.")}</p>
      <ul>
        {files?.map((f) => (
          <li key={f.path} title={f.path}>
            <span className="missing-name">{f.name}</span>
            <span className="missing-clips">{f.clips.join(", ")}</span>
            <button type="button" aria-label={t("Choose a file for {name}", { name: f.name })} disabled={looking} onClick={() => void choose(f.path)}>
              {t("Choose…")}
            </button>
          </li>
        ))}
      </ul>
      <p className="missing-said" role="status">{said}</p>
    </Dialog>
  );
}
