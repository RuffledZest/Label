import { useRef, useState, type ReactNode } from "react";
import { send } from "../bridge/client";
import type { KnownVoice } from "../bridge/protocol";
import { MenuList } from "../components/Menu";
import { t } from "../i18n/i18n";
import { loadKnownVoices } from "./knownVoices";
import { requestVoiceTerms } from "./terms";
import { knownChoices, voiceNotice, type Voice } from "./voices";

/** A vocal track's voice: a press lists the voices used before, the last one first. With none to
    list (the first voice, or the Label Vocal plugin) it asks for a folder at once. */
export function TrackVoiceButton({ trackId, voice, className, title, onNotice, children }: {
  trackId: string;
  voice: Voice | null;
  className: string;
  title: string;
  onNotice: (message: string) => void;
  children: ReactNode;
}) {
  const button = useRef<HTMLButtonElement>(null);
  const [voices, setVoices] = useState<KnownVoice[] | null>(null);
  const choose = (path?: string) =>
    send({ type: "vocal.setVoice", trackId, path }).then((r) => {
      const notice = voiceNotice(r);
      if (notice) onNotice(notice);
    });

  const open = async () => {
    if (voices) return setVoices(null);
    const known = await loadKnownVoices();
    if (known.length === 0) void choose();
    else setVoices(known);
  };

  return (
    <>
      <button ref={button} type="button" className={className} data-error={voice ? voice.error !== null : undefined} aria-haspopup="menu" aria-expanded={!!voices} title={title} onClick={open}>
        {children}
      </button>
      {voices && (
        <MenuList
          label={t("Voice")}
          items={[
            ...knownChoices(voices, voice?.path).map((c) => ({ label: c.label, checked: c.checked, onSelect: () => void (c.checked || choose(c.voice.path)) })),
            { separator: true as const },
            { label: t("Choose voice folder…"), onSelect: () => void choose() },
            ...(voice && !voice.error ? [{ label: t("Terms of {name}…", { name: voice.name }), onSelect: () => requestVoiceTerms(voice.path) }] : []),
          ]}
          anchorOf={() => button.current?.getBoundingClientRect() ?? null}
          isTrigger={(target) => !!button.current?.contains(target)}
          onClose={(refocus) => {
            setVoices(null);
            if (refocus) button.current?.focus();
          }}
        />
      )}
    </>
  );
}
