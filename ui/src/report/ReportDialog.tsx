import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { currentLanguage, t } from "../i18n/i18n";
import { issueUrl, reportText } from "./report";
import "./report.css";

/** Help → Report a Problem…: what happened, in the user's words, with what a report always needs (the
    version, the computer, its sound, where Label last crashed) filled in and shown. It goes to
    the project's page for a new issue (GitHub gets the text when that page opens, and it's public once
    the user submits it), or is copied for its Discord server, where the user pastes it. */
export function ReportDialog({ repository, community, onClose, onNotice }: { repository: string; community: string; onClose: () => void; onNotice: (message: string) => void }) {
  const [happened, setHappened] = useState("");
  const [details, setDetails] = useState<{ system: string; crash: { time: string; text: string } | null } | null>(null);
  const [withCrash, setWithCrash] = useState(true);
  const [copied, setCopied] = useState(false);
  const box = useRef<HTMLTextAreaElement>(null);

  useEffect(() => {
    box.current?.focus();
    void send({ type: "app.problemDetails" }).then((r) => (r.ok ? setDetails(r) : onNotice(r.error)));
  }, [onNotice]);

  const report = reportText(happened, details?.system ?? "", withCrash ? (details?.crash?.text ?? null) : null);

  const copy = async () => {
    try {
      await navigator.clipboard.writeText(report);
      return true;
    } catch {
      onNotice(t("Couldn't copy to the clipboard."));
      return false;
    }
  };

  const goToDiscord = async () => {
    if (!(await copy())) return;
    const r = await send({ type: "app.openLink", url: community });
    if (!r.ok) return onNotice(r.error);
    onNotice(t("The report is copied: paste it into a message on Discord (Ctrl+V)."));
    onClose();
  };

  const go = async () => {
    const { url, fits } = issueUrl(repository, report);
    if (!fits && !(await copy())) return;
    const r = await send({ type: "app.openLink", url });
    if (!r.ok) return onNotice(r.error);
    if (!fits) onNotice(t("The report is copied: paste it into the page that opened (Ctrl+V)."));
    onClose();
  };

  return (
    <Dialog
      title={t("Report a Problem")}
      className="report-dialog"
      actions={[
        { label: t("Cancel"), onClick: onClose },
        { label: copied ? t("Copied") : t("Copy"), onClick: () => void copy().then(setCopied), disabled: !details },
        ...(community ? [{ label: t("Copy and Open Discord"), onClick: () => void goToDiscord(), disabled: !details }] : []),
        { label: t("Continue on GitHub"), kind: "primary", onClick: () => void go(), disabled: !details },
      ]}
      onCancel={onClose}
    >
      <label className="report-happened">
        <span>{t("What happened, and what did you do just before?")}</span>
        <textarea ref={box} value={happened} maxLength={5000} onChange={(e) => { setHappened(e.target.value); setCopied(false); }} />
      </label>
      {details && (
        <>
          <h3 className="report-heading">{t("Added to the report")}</h3>
          <pre className="report-details" tabIndex={0} aria-label={t("Added to the report")}>
            {details.system}
            {details.crash && withCrash && `\n\n${details.crash.text}`}
          </pre>
          {details.crash && (
            <label className="report-crash">
              <input type="checkbox" checked={withCrash} onChange={(e) => setWithCrash(e.target.checked)} />
              {t("With the crash of {when}", { when: new Date(details.crash.time).toLocaleString(currentLanguage(), { dateStyle: "medium", timeStyle: "short" }) })}
            </label>
          )}
        </>
      )}
      <p className="report-note">{t("GitHub opens with this filled in; on Discord, paste it into a message. Others can read it once you submit it there.")}</p>
    </Dialog>
  );
}
