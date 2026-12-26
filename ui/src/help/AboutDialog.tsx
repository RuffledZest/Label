import { send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { Mark } from "../components/Mark";
import { t } from "../i18n/i18n";
import "./help.css";

export type AppIdentity = { name: string; version: string; repository: string; community: string };

/** Help → About: the version, the licence, what Label sends where (nothing, by itself), and links to
    the project's pages. The engine opens only the project's own pages (engine/bridge/Links.h). */
export function AboutDialog({ app, onClose, onNotice }: { app: AppIdentity | null; onClose: () => void; onNotice: (message: string) => void }) {
  const open = (path: string) => {
    if (!app?.repository) return;
    send({ type: "app.openLink", url: app.repository + path }).then((r) => !r.ok && onNotice(r.error));
  };

  return (
    <Dialog title={app ? `${app.name} ${app.version}` : t("About")} className="about-dialog" actions={[{ label: t("Close"), kind: "primary", onClick: onClose }]} onCancel={onClose}>
      <div className="about">
        <div className="about-mark"><Mark size={44} /></div>
        <p>{t("An open-source DAW where Vocal is a track type. Early release: keep backups of songs you care about.")}</p>
        <p className="about-privacy">{t("Label sends nothing anywhere by itself: no accounts, no analytics, no update checks. The AI assistant, if you set it up, talks only to the provider you chose, with your key. Crash reports stay on this computer.")}</p>
        <p className="about-licence">{t("Free software under the GNU AGPL v3. Voices are your own: Label never bundles or downloads any.")}</p>
        {app?.repository && (
          <div className="about-links">
            <button type="button" className="about-link" onClick={() => open("")}>{t("Project page")}</button>
            <button type="button" className="about-link" onClick={() => open("/blob/main/PRIVACY.md")}>{t("Privacy")}</button>
            <button type="button" className="about-link" onClick={() => open("/blob/main/THIRD_PARTY.md")}>{t("Licences of the parts Label uses")}</button>
            <button type="button" className="about-link" onClick={() => open("/blob/main/CHANGELOG.md")}>{t("What's new")}</button>
          </div>
        )}
      </div>
    </Dialog>
  );
}
