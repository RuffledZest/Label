import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { SongTemplate } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";
import { refreshTrackTemplates } from "./trackTemplates";
import "./templates.css";

/** The song templates, built-in first (template.list); reloads after a delete. */
export function useTemplates(onError: (message: string) => void) {
  const [templates, setTemplates] = useState<SongTemplate[] | null>(null);
  const reload = () =>
    void send({ type: "template.list" }).then((r) => {
      if (r.ok) setTemplates(r.templates);
      else onError(r.error);
    });
  useEffect(reload, []);
  return { templates, reload };
}

/**
 * File → New from Template… (arranging step 7b): a built-in starting point (Song, Vocal only,
 * Instrumental) or one of the user's own (Save as Template…), which can be deleted here.
 */
export function TemplatesDialog({ onChoose, onClose, onError }: { onChoose: (id: string) => void; onClose: () => void; onError: (message: string) => void }) {
  const { templates, reload } = useTemplates(onError);
  const [deleting, setDeleting] = useState<SongTemplate | null>(null);

  const remove = async (template: SongTemplate) => {
    setDeleting(null);
    const reply = await send({ type: "template.delete", id: template.id });
    if (!reply.ok) onError(reply.error);
    reload();
  };

  const own = templates?.filter((x) => !x.builtIn) ?? [];

  return (
    <Dialog title={t("New from Template")} className="templates-dialog" actions={[{ label: t("Cancel"), onClick: onClose }]} onCancel={onClose}>
      {!templates ? (
        <p className="templates-note">{t("Reading templates…")}</p>
      ) : (
        <>
          <ul className="templates-list" aria-label={t("Built-in templates")}>
            {templates.filter((x) => x.builtIn).map((x) => (
              <li key={x.id}>
                <button type="button" className="template" onClick={() => onChoose(x.id)}>
                  <span className="template-name">{t(x.name)}</span>
                  <span className="template-description">{t(x.description)}</span>
                </button>
              </li>
            ))}
          </ul>
          <h3 className="templates-heading">{t("Yours")}</h3>
          {own.length === 0 ? (
            <p className="templates-note">{t("None yet. File → Save as Template… keeps a song's tracks, sounds and settings as one.")}</p>
          ) : (
            <ul className="templates-list" aria-label={t("Your templates")}>
              {own.map((x) => (
                <li key={x.id} className="template-row">
                  <button type="button" className="template" onClick={() => onChoose(x.id)}>
                    <span className="template-name">{x.name}</span>
                  </button>
                  {deleting?.id === x.id ? (
                    <span className="template-confirm">
                      <button type="button" className="template-delete" data-danger="true" onClick={() => void remove(x)}>{t("Delete")}</button>
                      <button type="button" className="template-delete" onClick={() => setDeleting(null)}>{t("Keep")}</button>
                    </span>
                  ) : (
                    <button type="button" className="template-delete" aria-label={t("Delete template {name}", { name: x.name })} onClick={() => setDeleting(x)}>{t("Delete…")}</button>
                  )}
                </li>
              ))}
            </ul>
          )}
        </>
      )}
    </Dialog>
  );
}

/**
 * File → Save as Template…: the song as it is now (tracks, sounds, mixer, clips and their audio)
 * becomes one of the user's templates. The song itself stays as it is.
 */
export function SaveTemplateDialog({ suggestedName, trackId, onClose, onDone }: {
  suggestedName: string;
  /** Saves this track as a track template instead of the song as a song template. */
  trackId?: string;
  onClose: () => void;
  onDone: (message: string) => void;
}) {
  const [name, setName] = useState(suggestedName);
  const [error, setError] = useState<string | null>(null);
  const [replacing, setReplacing] = useState(false);

  const save = async (overwrite: boolean) => {
    const reply = trackId
      ? await send({ type: "trackTemplate.save", id: trackId, name, overwrite })
      : await send({ type: "template.save", name, overwrite });
    if (reply.ok && trackId) {
      void refreshTrackTemplates();
      return onDone(t("Saved the track template “{name}”. + Track adds it.", { name: name.trim() }));
    }
    if (reply.ok) return onDone(t("Saved the template “{name}”. File → New from Template… starts a song from it.", { name: name.trim() }));
    if (reply.code === "exists") return setReplacing(true);
    setError(reply.error);
  };

  return (
    <Dialog
      title={trackId ? t("Save as Track Template") : t("Save as Template")}
      className="templates-dialog"
      actions={
        replacing
          ? [
              { label: t("Cancel"), onClick: () => setReplacing(false) },
              { label: t("Replace"), kind: "danger", onClick: () => void save(true) },
            ]
          : [
              { label: t("Cancel"), onClick: onClose },
              { label: t("Save"), kind: "primary", onClick: () => void save(false) },
            ]
      }
      onCancel={onClose}
    >
      <label className="templates-name">
        <span>{t("Name")}</span>
        <input
          autoFocus
          value={name}
          onChange={(e) => {
            setName(e.target.value);
            setReplacing(false);
            setError(null);
          }}
          onKeyDown={(e) => {
            if (e.key === "Enter" && name.trim()) void save(false);
          }}
        />
      </label>
      <p className="templates-note" role="status">
        {replacing
          ? t("A template named “{name}” already exists. Replace it?", { name: name.trim() })
          : (error ??
            (trackId
              ? t("Keeps the track's sound, effects and mix (not its clips, automation or sends). + Track adds a copy.")
              : t("Keeps the tracks, sounds, mixer and clips (audio included). New from Template… starts a new song from it.")))}
      </p>
    </Dialog>
  );
}
