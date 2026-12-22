import { Fragment, useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { VoiceTerms } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { needsReminder, reminderText, termsTabs } from "./terms";
import type { Voice } from "./voices";
import "./terms.css";

/**
 * A voice's own terms: its readme, terms, licence and credits files, and its vocoder's, as the
 * voice's author wrote them. Label shows them and doesn't judge them, except to point out a
 * vocoder whose licence says non-commercial, which is easy to miss when the voice itself allows
 * commercial use. t("Done") remembers that this version of the terms was read on this PC.
 */
export function VoiceTermsDialog({ path, onClose, onNotice }: { path: string; onClose: () => void; onNotice: (message: string) => void }) {
  const [terms, setTerms] = useState<VoiceTerms | null>(null);
  const [tab, setTab] = useState(0);

  useEffect(() => {
    let live = true;
    send({ type: "voice.terms", path }).then((r) => {
      if (!live) return;
      if (r.ok) setTerms(r);
      else {
        onNotice(r.error);
        onClose();
      }
    });
    return () => {
      live = false;
    };
  }, [path, onClose, onNotice]);

  const tabs = terms ? termsTabs(terms) : [];
  const shown = tabs[Math.min(tab, tabs.length - 1)];
  const vocoder = terms?.vocoder ?? null;

  const done = () => {
    void send({ type: "voice.markTermsRead", path });
    onClose();
  };

  return (
    <Dialog
      title={terms ? terms.name : t("Voice terms")}
      className="voice-terms-dialog"
      actions={[
        { label: t("Show in folder"), onClick: () => void send({ type: "app.reveal", path: shown?.path ?? path }) },
        { label: t("Done"), kind: "primary", onClick: done },
      ]}
      onCancel={onClose}
    >
      {!terms ? (
        <p className="terms-loading" aria-busy="true">{t("Reading the voice's files…")}</p>
      ) : (
        <div className="terms">
          <p className="terms-who">
            {terms.kind === "diffsinger" ? t("DiffSinger voice") : t("UTAU voicebank")}
            {terms.author && <> {t("by {author}", { author: terms.author })}</>}
            {terms.web && (
              <>
                {" · "}
                <span className="terms-web">{terms.web}</span>
              </>
            )}
          </p>

          {vocoder?.nonCommercial && (
            <div className="terms-warning" role="note">
              <strong>{t("Its vocoder, {vocoder}, has a licence that limits commercial use:", { vocoder: vocoder.name })}</strong>
              <span className="terms-warning-line">{vocoder.nonCommercialLine}</span>
              <span>{t("Check it before you sell or monetise music sung with this voice, even if the voice's own terms allow it.")}</span>
            </div>
          )}
          {vocoder && !vocoder.installed && (
            <p className="terms-note">
              {t("It sings through the vocoder {vocoder}, which isn't installed, so its licence can't be shown here.", { vocoder: vocoder.name || "?" })}
            </p>
          )}

          {tabs.length === 0 ? (
            <p className="terms-empty">
              {t("This voice came with no readme, terms or licence file. Check the page you downloaded it from for its terms of use.")}
            </p>
          ) : (
            <div className="terms-docs">
              <div className="terms-tabs" role="tablist" aria-label={t("Files")} aria-orientation="vertical">
                {tabs.map((d, i) => (
                  <Fragment key={d.path}>
                    {d.group === "vocoder" && (i === 0 || tabs[i - 1].group !== "vocoder") && (
                      <span className="terms-tab-group" role="presentation">{t("Vocoder")}</span>
                    )}
                    <button
                      type="button"
                      role="tab"
                      id={`terms-tab-${i}`}
                      aria-selected={shown === d}
                      aria-controls="terms-text"
                      className="terms-tab"
                      data-group={d.group}
                      onClick={() => setTab(i)}
                    >
                      <span className="terms-tab-name">{d.name}</span>
                    </button>
                  </Fragment>
                ))}
              </div>
              <pre id="terms-text" className="terms-text" role="tabpanel" aria-labelledby={`terms-tab-${tabs.indexOf(shown!)}`} tabIndex={0}>
                {shown?.text}
                {shown?.truncated && "\n\n(The file goes on: open it from its folder to read the rest.)"}
              </pre>
            </div>
          )}
        </div>
      )}
    </Dialog>
  );
}

/**
 * The first-use reminder: when the song sings with a voice whose terms haven't been read on this
 * PC, a line in the status bar offers to show them. It never covers anything: dismissing it hides
 * it until Label starts again; reading the terms (Done) hides it for good, until the voice's files
 * change.
 */
export function VoiceTermsReminder({ voices, onOpen }: { voices: Voice[]; onOpen: (path: string) => void }) {
  const asked = useRef(new Set<string>());
  const [due, setDue] = useState<VoiceTerms[]>([]);
  const [dismissed, setDismissed] = useState<string[]>([]);

  const paths = voices.map((v) => v.path).join("\n");
  useEffect(() => {
    for (const path of paths ? paths.split("\n") : []) {
      if (asked.current.has(path)) continue;
      asked.current.add(path);
      send({ type: "voice.terms", path, brief: true }).then((r) => {
        if (r.ok && needsReminder(r)) setDue((d) => [...d, r]);
      });
    }
  }, [paths]);

  const current = due.find((t) => !dismissed.includes(t.path) && voices.some((v) => v.path === t.path));
  if (!current) return null;

  const dismiss = () => setDismissed((d) => [...d, current.path]);
  const text = reminderText(current);

  return (
    <div className="terms-reminder" role="status" data-warning={!!text.warning}>
      <span className="terms-reminder-dot" aria-hidden="true" />
      <span className="terms-reminder-text" title={[current.name, t(text.lead), text.warning && t(text.warning)].filter(Boolean).join(" ")}>
        <strong>{current.name}</strong> {t(text.lead)}
        {text.warning && <span className="terms-reminder-warning"> {t(text.warning)}</span>}
      </span>
      <button
        type="button"
        className="terms-reminder-read"
        onClick={() => {
          dismiss();
          onOpen(current.path);
        }}
      >
        {t("Read terms")}
      </button>
      <button type="button" className="notice-close terms-reminder-close" aria-label={t("Not now")} title={t("Not now")} onClick={dismiss}>
        <svg viewBox="0 0 12 12" aria-hidden="true">
          <path d="M3 3l6 6M9 3l-6 6" />
        </svg>
      </button>
    </div>
  );
}

/** File → Song credits: every voice the song sings with, to copy or save next to a release. */
export function SongCreditsDialog({ songName, onClose, onNotice }: { songName: string; onClose: () => void; onNotice: (message: string) => void }) {
  const [credits, setCredits] = useState<{ voices: number; text: string } | null>(null);
  const [copied, setCopied] = useState(false);

  useEffect(() => {
    send({ type: "project.credits" }).then((r) => (r.ok ? setCredits(r) : onNotice(r.error)));
  }, [onNotice]);

  const copy = async () => {
    if (!credits) return;
    try {
      await navigator.clipboard.writeText(credits.text);
      setCopied(true);
    } catch {
      onNotice(t("Couldn't copy the credits. Select the text and press Ctrl+C instead."));
    }
  };

  const save = async () => {
    if (!credits) return;
    const r = await send({ type: "app.saveText", text: credits.text, name: `${songName} - credits.txt` });
    if (!r.ok) onNotice(r.error);
    else if (r.path) onNotice(t("Saved {path}", { path: r.path }));
  };

  return (
    <Dialog
      title={t("Song credits")}
      className="credits-dialog"
      actions={[
        { label: copied ? t("Copied") : t("Copy"), onClick: () => void copy() },
        { label: t("Save…"), onClick: () => void save() },
        { label: t("Close"), kind: "primary", onClick: onClose },
      ]}
      onCancel={onClose}
    >
      <p>
        {credits === null
          ? t("Gathering the voices' credits…")
          : credits.voices === 0
            ? t("This song doesn't sing with any voice yet.")
            : t(credits.voices === 1 ? "The voice this song sings with, from its own files. Many voices ask to be credited when you share music made with them." : "The {count} voices this song sings with, from their own files. Many voices ask to be credited when you share music made with them.", { count: credits.voices })}
      </p>
      <textarea className="credits-text" readOnly value={credits?.text ?? ""} aria-label={t("Credits")} spellCheck={false} />
    </Dialog>
  );
}
