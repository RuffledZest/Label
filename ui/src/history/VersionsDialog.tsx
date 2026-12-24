import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { currentLanguage, t } from "../i18n/i18n";
import { byDay } from "./versionTimes";
import "./history.css";
import "./versions.css";

/** The song as earlier saves left it (File → Earlier Versions…). Opening one leaves the saved song as it
    is until the user saves, so looking costs nothing. */
export function VersionsDialog({ untitled, onOpen, onClose }: { untitled: boolean; onOpen: (id: string) => void; onClose: () => void }) {
  const [versions, setVersions] = useState<{ id: string; savedAt: string }[] | null>(null);
  const [error, setError] = useState("");

  useEffect(() => {
    send({ type: "project.versions" }).then((r) => (r.ok ? setVersions(r.versions) : setError(r.error)));
  }, []);

  return (
    <Dialog title={t("Earlier Versions")} className="history-dialog" actions={[{ label: t("Close"), kind: "primary", onClick: onClose }]} onCancel={onClose}>
      {error && <p role="alert">{error}</p>}
      {versions?.length === 0 && (
        <p>{untitled ? t("Save the song first. From then on, each save keeps the one before it here.") : t("None yet. Each save keeps the one before it here.")}</p>
      )}
      {!!versions?.length && (
        <>
          <div className="history-list">
            {byDay(versions, new Date(), currentLanguage()).map(({ day, versions: saved }) => (
              <section key={day} aria-label={day}>
                <h3 className="versions-day">{day}</h3>
                {saved.map((v) => (
                  <button key={v.id} type="button" className="history-step" onClick={() => onOpen(v.id)}>
                    <span className="history-name">{v.time}</span>
                    <span className="versions-open" aria-hidden="true">{t("Open")}</span>
                  </button>
                ))}
              </section>
            ))}
          </div>
          <p className="history-hint">{t("The song as it was saved at that time. Your saved song stays as it is until you save.")}</p>
        </>
      )}
    </Dialog>
  );
}
