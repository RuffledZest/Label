import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { MidiClipState } from "../bridge/protocol";
import { Menu, type MenuItem } from "../components/Menu";
import { requestVoiceTerms } from "./terms";
import { voiceChoices, type Voice } from "./voices";

type Props = {
  clip: MidiClipState;
  trackVoice: Voice | null;
  /** The song's voices (songVoices). */
  voices: Voice[];
  onNotice: (message: string) => void;
};

/**
 * Which voice a vocal clip sings with: its track's (the default), or its own, so one track can
 * hold a duet. Lists the voices already in the song first; t("Choose voice folder…") finds another.
 */
export function clipVoiceItems({ clip, trackVoice, voices, onNotice }: Props): MenuItem[] {
  const choose = (command: { path?: string; trackVoice?: boolean }) =>
    send({ type: "clip.setVoice", id: clip.id, ...command }).then((r) => {
      if (!r.ok) onNotice(r.error);
    });

  const choices = voiceChoices(clip, trackVoice, voices);
  const items: MenuItem[] = [
    { label: choices.trackVoice.label, checked: choices.trackVoice.checked, onSelect: () => choose({ trackVoice: true }) },
    ...choices.others.map((c) => ({ label: c.label, checked: c.checked, onSelect: () => choose({ path: c.voice.path }) })),
    { separator: true as const },
    { label: t("Choose voice folder…"), onSelect: () => choose({}) },
  ];

  const sung = clip.voice ?? trackVoice;
  if (sung && !sung.error) items.push({ label: t("Terms of {name}…", { name: sung.name }), onSelect: () => requestVoiceTerms(sung.path) });
  return items;
}

/** The same as a menu in the editor's bar, showing the voice's name. */
export function ClipVoiceMenu(props: Props) {
  const { clip, trackVoice } = props;
  const own = clip.voice;
  const name = own ? own.name : (trackVoice?.name ?? t("No voice"));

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
