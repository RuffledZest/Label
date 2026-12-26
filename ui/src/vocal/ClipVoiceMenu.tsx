import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { KnownVoice, MidiClipState } from "../bridge/protocol";
import { Menu, type MenuItem } from "../components/Menu";
import { requestVoiceTerms } from "./terms";
import { VoicePicture } from "./VoicePicture";
import { colourChoices, knownChoices, sungName, voiceNotice, voiceChoices, type Voice } from "./voices";

type Props = {
  clip: MidiClipState;
  trackVoice: Voice | null;
  /** The song's voices (songVoices). */
  voices: Voice[];
  /** Voices used before (useKnownVoices). */
  known: KnownVoice[];
  onNotice: (message: string) => void;
};

/**
 * Which voice a vocal clip sings with: its track's (the default), or its own, so one track can
 * hold a duet. Lists the voices already in the song first, then the others used before;
 * "Choose voice folder…" and "Install voice from ZIP…" bring a new one.
 */
export function clipVoiceItems({ clip, trackVoice, voices, known, onNotice }: Props): MenuItem[] {
  const choose = (command: { path?: string; zip?: boolean; trackVoice?: boolean }) =>
    send({ type: "clip.setVoice", id: clip.id, ...command }).then((r) => {
      const notice = voiceNotice(r);
      if (notice) onNotice(notice);
    });

  const choices = voiceChoices(clip, trackVoice, voices);
  const before = knownChoices(known, clip.voice?.path, [...(trackVoice ? [trackVoice.path] : []), ...voices.map((v) => v.path)]);
  const sung = clip.voice ?? trackVoice;
  const colours = colourChoices(sung);
  const items: MenuItem[] = [
    ...colours.map((c) => ({ label: c.label, checked: c.checked, onSelect: () => void (c.checked || send({ type: "clip.setSpeaker", id: clip.id, speaker: c.speaker }).then((r) => !r.ok && onNotice(r.error))) })),
    ...(colours.length ? [{ separator: true as const }] : []),
    { label: choices.trackVoice.label, checked: choices.trackVoice.checked, onSelect: () => choose({ trackVoice: true }) },
    ...choices.others.map((c) => ({ label: c.label, checked: c.checked, picture: <VoicePicture path={c.voice.path} letter={c.voice.name} />, onSelect: () => choose({ path: c.voice.path }) })),
    ...(before.length ? [{ separator: true as const }] : []),
    ...before.map((c) => ({ label: c.label, checked: c.checked, picture: <VoicePicture path={c.voice.path} letter={c.voice.name} />, onSelect: () => choose({ path: c.voice.path }) })),
    { separator: true as const, pin: true },
    { label: t("Choose voice folder…"), onSelect: () => choose({}) },
    { label: t("Install voice from ZIP…"), onSelect: () => choose({ zip: true }) },
  ];

  if (sung && !sung.error) items.push({ label: t("Terms of {name}…", { name: sung.name }), onSelect: () => requestVoiceTerms(sung.path) });
  return items;
}

/** The same as a menu in the editor's bar, showing the voice's name. */
export function ClipVoiceMenu(props: Props) {
  const { clip, trackVoice } = props;
  const own = clip.voice;
  const name = own ? sungName(own) : trackVoice ? sungName(trackVoice) : t("No voice");

  return (
    <Menu
      label={t("Voice for {name}", { name: clip.name })}
      items={clipVoiceItems(props)}
      buttonClassName="menu-button pr-clip-voice"
      buttonContent={
        <>
          <span className="pr-clip-voice-label">{t("Voice")}</span>
          <span className="pr-clip-voice-name" data-own={!!own} data-error={!!own?.error}
            title={own ? (own.error ?? `${own.path}\n${t("This clip's own voice")}`) : t("The track's voice")}>
            {own?.error ? t("{name} (can't load)", { name }) : name}
          </span>
        </>
      }
    />
  );
}
