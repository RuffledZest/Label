import { useRef, useState, type ReactNode } from "react";
import { send } from "../bridge/client";
import type { KnownVoice } from "../bridge/protocol";
import { MenuList } from "../components/Menu";
import { t } from "../i18n/i18n";
import { loadKnownVoices } from "./knownVoices";
import { requestVoiceTerms } from "./terms";
import { VoicePicture } from "./VoicePicture";
import { colourChoices, knownChoices, voiceNotice, type Voice } from "./voices";

/** A vocal track's voice: a press lists the voices used before, the last one first, and the ways to
    bring another. The Label Vocal plugin keeps no list: there it asks for a folder at once, unless the
    voice has colours to choose from. */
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
  const [plugin, setPlugin] = useState(false);
  const choose = (how: { path?: string; zip?: boolean } = {}) =>
    send({ type: "vocal.setVoice", trackId, ...how }).then((r) => {
      const notice = voiceNotice(r);
      if (notice) onNotice(notice);
    });

  const colours = colourChoices(voice);

  const open = async () => {
    if (voices) return setVoices(null);
    const known = await loadKnownVoices();
    setPlugin(!known);
    if (known || colours.length) setVoices(known ?? []);
    else void choose();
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
            ...colours.map((c) => ({ label: c.label, checked: c.checked, onSelect: () => void (c.checked || send({ type: "vocal.setSpeaker", trackId, speaker: c.speaker }).then((r) => !r.ok && onNotice(r.error))) })),
            ...(colours.length ? [{ separator: true as const }] : []),
            ...knownChoices(voices, voice?.path).map((c) => ({ label: c.label, checked: c.checked, picture: <VoicePicture path={c.voice.path} letter={c.voice.name} />, onSelect: () => void (c.checked || choose({ path: c.voice.path })) })),
            ...(voices.length ? [{ separator: true as const, pin: true }] : []),
            { label: t("Choose voice folder…"), onSelect: () => void choose() },
            ...(plugin ? [] : [{ label: t("Install voice from ZIP…"), onSelect: () => void choose({ zip: true }) }]),
            ...(voice && !voice.error && !plugin ? [{ label: t("Terms of {name}…", { name: voice.name }), onSelect: () => requestVoiceTerms(voice.path) }] : []),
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
