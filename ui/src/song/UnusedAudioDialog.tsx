import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { UnusedAudio } from "../bridge/protocol";
import { formatSize } from "../browser/items";
import { Dialog, type DialogAction } from "../components/Dialog";
import { t } from "../i18n/i18n";
import { onUnusedAudioRequest } from "./unusedAudio";
import "./unusedAudio.css";

const sizeOf = (files: UnusedAudio["files"]) => files.reduce((sum, f) => sum + f.bytes, 0);

/** The recordings and sounds nothing in the song plays any more, and a button that moves them to the
    computer's bin. */
export function UnusedAudioDialog({ onNotice }: { onNotice: (message: string) => void }) {
  const [open, setOpen] = useState(false);
  useEffect(() => onUnusedAudioRequest(() => setOpen(true)), []);
  return open ? <Opened onNotice={onNotice} onClose={() => setOpen(false)} /> : null;
}

function Opened({ onNotice, onClose }: { onNotice: (message: string) => void; onClose: () => void }) {
  const [found, setFound] = useState<UnusedAudio | null>(null);
  const [error, setError] = useState("");
  const [withVersions, setWithVersions] = useState(false);
  const [busy, setBusy] = useState(false);

  useEffect(() => {
    send({ type: "project.unusedAudio" }).then((r) => (r.ok ? setFound(r) : setError(r.error)));
  }, []);

  const files = found ? [...found.files, ...(withVersions ? found.versionFiles : [])] : [];
  const nothing = found !== null && !found.files.length && !found.versionFiles.length;

  const remove = async () => {
    setBusy(true);
    const r = await send({ type: "project.removeUnusedAudio", versions: withVersions });
    if (!r.ok) {
      setBusy(false);
      return setError(r.error);
    }
    onNotice(r.kept
      ? t("{count} files couldn't be moved: another program may be using them.", { count: r.kept })
      : t("{size} moved to the computer's bin.", { size: formatSize(r.bytes) }));
    onClose();
  };

  const actions: DialogAction[] = nothing || error
    ? [{ label: t("Close"), kind: "primary", onClick: onClose }]
    : [
        { label: t("Cancel"), onClick: onClose },
        { label: t("Move to Bin"), kind: "primary", disabled: busy || !files.length, onClick: () => void remove() },
      ];

  return (
    <Dialog title={t("Remove Unused Audio")} className="unused-audio" actions={actions} onCancel={onClose}>
      {error && <p role="alert">{error}</p>}
      {!error && !found && <p role="status">{t("Looking through the song…")}</p>}
      {!error && nothing && <p>{t("The song uses all of its audio.")}</p>}
      {!error && found && !nothing && (
        <>
          <p>
            {found.files.length
              ? t(found.files.length > 1 ? "No clip, take, pad or sampler plays these {count} files ({size})." : "No clip, take, pad or sampler plays this file ({size}).", { count: found.files.length, size: formatSize(sizeOf(found.files)) })
              : t("Everything else is used, but some audio is only in earlier versions of the song.")}
          </p>
          {files.length > 0 && (
            <ul className="unused-audio-list" tabIndex={0} aria-label={t("Files")}>
              {files.map((f) => (
                <li key={f.name}>
                  <span title={f.name}>{f.name}</span>
                  <span>{formatSize(f.bytes)}</span>
                </li>
              ))}
            </ul>
          )}
          {found.versionFiles.length > 0 && (
            <label className="unused-audio-versions">
              <input type="checkbox" checked={withVersions} onChange={(e) => setWithVersions(e.target.checked)} />
              <span>
                {t(found.versionFiles.length > 1 ? "Also {count} files ({size}) that only earlier versions use" : "Also 1 file ({size}) that only earlier versions use", { count: found.versionFiles.length, size: formatSize(sizeOf(found.versionFiles)) })}
                <small>{t("Those versions ({count}) go to the bin too.", { count: found.versions })}</small>
              </span>
            </label>
          )}
          <p className="unused-audio-hint">{t("The song plays the same afterwards. Edits made before can't be undone any more.")}</p>
        </>
      )}
    </Dialog>
  );
}
