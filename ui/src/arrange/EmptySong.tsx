import { send } from "../bridge/client";
import type { InstrumentPreset } from "../bridge/protocol";
import { pieces, t } from "../i18n/i18n";
import { useTemplates } from "../templates/TemplatesDialog";

type Props = {
  presets: InstrumentPreset[];
  onImport: () => void;
  onOpen: () => void;
  /** Starts from a template: this empty song is replaced by it. */
  onTemplate: (id: string) => void;
  onNotice: (message: string) => void;
};

/** What an empty song shows: the ways to start, and where the song's basics live. */
export function EmptySong({ presets, onImport, onOpen, onTemplate, onNotice }: Props) {
  const { templates } = useTemplates(onNotice);
  const add = (command: Parameters<typeof send>[0]) =>
    send(command).then((r) => {
      if (!r.ok) onNotice(r.error);
    });

  return (
    <section className="empty-song" aria-labelledby="empty-song-title">
      <h2 id="empty-song-title">{t("Start a song")}</h2>

      <div className="empty-song-options">
        <div className="empty-song-option">
          <h3>{t("Play an instrument")}</h3>
          <p>{t("A track of notes you draw in the piano roll.")}</p>
          <div className="empty-song-chips">
            {/* Ones that play at once: a sampler needs a sound first. */}
            {presets.filter((p) => !p.group && p.id !== "sampler").map((p) => (
              <button key={p.id} type="button" className="chip" onClick={() => add({ type: "track.add", kind: "instrument", preset: p.id })}>
                {p.name}
              </button>
            ))}
          </div>
        </div>

        <div className="empty-song-option">
          <h3>{t("Write a vocal")}</h3>
          <p>{t("Notes with lyrics, sung by a voice you have: a UTAU voicebank or a DiffSinger voice.")}</p>
          <div className="empty-song-chips">
            <button type="button" className="chip" onClick={() => add({ type: "track.add", kind: "vocal" })}>
              {t("Vocal track")}
            </button>
            <button type="button" className="chip" onClick={onImport} title={t("A UTAU song (UST), an OpenUtau song (USTX) or a MIDI file with lyrics")}>
              {t("Import UST, USTX or MIDI…")}
            </button>
          </div>
        </div>

        <div className="empty-song-option">
          <h3>{t("Use recordings")}</h3>
          <p>{t("Audio files: loops, drums, stems. Or drop them on the timeline.")}</p>
          <div className="empty-song-chips">
            <button type="button" className="chip" onClick={onImport}>
              {t("Import audio…")} <kbd>Ctrl+I</kbd>
            </button>
            <button type="button" className="chip" onClick={onOpen}>
              {t("Open a song…")} <kbd>Ctrl+O</kbd>
            </button>
          </div>
        </div>
      </div>

      {templates && templates.length > 0 && (
        <div className="empty-song-templates">
          <h3>{t("Or start from a template")}</h3>
          <div className="empty-song-chips">
            {templates.map((template) => (
              <button key={template.id} type="button" className="chip" title={(template.builtIn ? t(template.description) : template.description) || undefined} onClick={() => onTemplate(template.id)}>
                {template.builtIn ? t(template.name) : template.name}
              </button>
            ))}
          </div>
        </div>
      )}

      <p className="empty-song-tips">
        {pieces("Set the tempo and time signature at the top. {K} turns the click on, {L} loops at the song's end (the End flag in the ruler), {Space} plays.").map((p, i) =>
          typeof p === "string" ? p : <kbd key={i}>{p.slot}</kbd>,
        )}
      </p>
    </section>
  );
}
