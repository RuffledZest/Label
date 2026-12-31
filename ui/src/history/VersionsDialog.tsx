import { useEffect, useRef, useState } from "react";
import { on, send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { currentLanguage, t } from "../i18n/i18n";
import { transport } from "../state/transport";
import { byDay } from "./versionTimes";
import "./history.css";
import "./versions.css";

/** The song as earlier saves left it (File → Earlier Versions…), to hear and to open. Opening one leaves the
    saved song as it is until the user saves, so looking costs nothing. */
export function VersionsDialog({ untitled, onOpen, onClose }: { untitled: boolean; onOpen: (id: string) => void; onClose: () => void }) {
  const [versions, setVersions] = useState<{ id: string; savedAt: string }[] | null>(null);
  const [error, setError] = useState("");

  useEffect(() => {
    send({ type: "project.versions" }).then((r) => (r.ok ? setVersions(r.versions) : setError(r.error)));
  }, []);

  const [heard, setHeard] = useState<{ id: string; ready: boolean } | null>(null);
  // Where the playhead is as this opens: every version is heard from there.
  const from = useRef(transport.positionNow());
  useEffect(() => {
    const off = on("browser.previewEnded", ({ path }) => setHeard((h) => (path === `version:${h?.id}` ? null : h)));
    return () => {
      off();
      void send({ type: "project.stopVersions" });
    };
  }, []);

  const listen = async (id: string) => {
    setError("");
    if (heard?.id === id) {
      setHeard(null);
      await send({ type: "browser.stopPreview" });
      return;
    }
    setHeard({ id, ready: false });
    const r = await send({ type: "project.hearVersion", id, from: from.current });
    setHeard((h) => (h?.id !== id ? h : r.ok ? { id, ready: true } : null));
    if (!r.ok) setError(r.error);
  };
  const listenButton = (id: string, name: string) => (
    <button
      type="button"
      className="versions-listen"
      aria-label={heard?.id === id ? t("Stop {name}", { name }) : t("Listen to {name}", { name })}
      aria-pressed={heard?.id === id}
      aria-busy={heard?.id === id && !heard.ready}
      onClick={() => void listen(id)}
    >
      {heard?.id !== id ? t("Listen") : heard.ready ? t("Stop") : t("Preparing…")}
    </button>
  );

  return (
    <Dialog title={t("Earlier Versions")} className="history-dialog" actions={[{ label: t("Close"), kind: "primary", onClick: onClose }]} onCancel={onClose}>
      {error && <p role="alert">{error}</p>}
      {versions?.length === 0 && (
        <p>{untitled ? t("Save the song first. From then on, each save keeps the one before it here.") : t("None yet. Each save keeps the one before it here.")}</p>
      )}
      {!!versions?.length && (
        <>
          <div className="history-list">
            <div className="versions-row">
              <span className="history-step versions-now">{t("Now")}</span>
              {listenButton("now", t("Now"))}
            </div>
            {byDay(versions, new Date(), currentLanguage()).map(({ day, versions: saved }) => (
              <section key={day} aria-label={day}>
                <h3 className="versions-day">{day}</h3>
                {saved.map((v) => (
                  <div key={v.id} className="versions-row">
                    <button type="button" className="history-step" onClick={() => onOpen(v.id)}>
                      <span className="history-name">{v.time}</span>
                      <span className="versions-open" aria-hidden="true">{t("Open")}</span>
                    </button>
                    {listenButton(v.id, v.time)}
                  </div>
                ))}
              </section>
            ))}
          </div>
          <p className="history-hint">{t("Listen plays 20 seconds from the playhead, each version as loud as the others. Open brings one back; your saved song stays as it is until you save.")}</p>
        </>
      )}
    </Dialog>
  );
}
