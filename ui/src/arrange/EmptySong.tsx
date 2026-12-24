import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { InstrumentPreset } from "../bridge/protocol";
import { Mark } from "../components/Mark";
import { pieces, t } from "../i18n/i18n";
import { recentPlaces } from "../state/recentSongs";
import { useTemplates } from "../templates/TemplatesDialog";
import { TrackIcon } from "./TrackIcon";

type Props = {
  presets: InstrumentPreset[];
  onImport: () => void;
  onOpen: () => void;
  onOpenRecent: (path: string) => void;
  /** Starts from a template: this empty song is replaced by it. */
  onTemplate: (id: string) => void;
  onNotice: (message: string) => void;
};

/** What an empty song shows: its first track, one click each, or a song to carry on with. */
export function EmptySong({ presets, onImport, onOpen, onOpenRecent, onTemplate, onNotice }: Props) {
  const { templates } = useTemplates(onNotice);
  const [paths, setPaths] = useState<string[]>([]);
  useEffect(() => {
    let gone = false;
    void send({ type: "project.recent" }).then((r) => r.ok && !gone && setPaths(r.songs));
    return () => {
      gone = true;
    };
  }, []);
  const recent = recentPlaces(paths);

  const add = (command: Parameters<typeof send>[0]) =>
    send(command).then((r) => {
      if (!r.ok) onNotice(r.error);
    });

  return (
    <section className="empty-song" aria-labelledby="empty-song-title">
      <header className="empty-song-head">
        <Mark size={28} />
        <h2 id="empty-song-title">{t("Start a song")}</h2>
        {templates?.some((x) => x.id === "demo") && (
          <button type="button" className="chip empty-song-demo" onClick={() => onTemplate("demo")} title={t("A short finished piece made with Label's own sounds, to play and take apart")}>
            {t("Open the demo song")}
          </button>
        )}
      </header>

      <div className="empty-song-main">
        <h3>{t("Add the first track")}</h3>
        <div className="start-tiles">
          <button type="button" className="start-tile" data-kind="vocal" onClick={() => add({ type: "track.add", kind: "vocal" })}
            title={t("Notes with lyrics, sung by a voice you have: a UTAU voicebank or a DiffSinger voice.")}>
            <TrackIcon name="vocal" />
            {t("Vocal")}
          </button>
          {/* Ones that play at once: a sampler needs a sound first. */}
          {presets.filter((p) => !p.group && p.id !== "sampler").map((p) => (
            <button key={p.id} type="button" className="start-tile" data-kind="instrument" title={t("A track of notes you draw in the piano roll.")}
              onClick={() => add({ type: "track.add", kind: "instrument", preset: p.id })}>
              <TrackIcon name={p.id} />
              {p.name}
            </button>
          ))}
          <button type="button" className="start-tile" data-kind="audio" title={t("Record a microphone or an instrument")} onClick={() => add({ type: "track.add", kind: "audio" })}>
            <TrackIcon name="audio" />
            {t("Audio")}
          </button>
        </div>

        {templates && templates.length > 0 && (
          <div className="empty-song-templates">
            <h3>{t("Or start from a template")}</h3>
            <div className="empty-song-chips">
              {templates.filter((x) => x.id !== "demo").map((template) => (
                <button key={template.id} type="button" className="chip" title={(template.builtIn ? t(template.description) : template.description) || undefined} onClick={() => onTemplate(template.id)}>
                  {template.builtIn ? t(template.name) : template.name}
                </button>
              ))}
            </div>
          </div>
        )}

        <div>
          <h3>{t("Or bring something in")}</h3>
          <div className="empty-song-chips">
            <button type="button" className="chip" onClick={onImport} title={t("Audio files, MIDI files, UTAU songs (UST), OpenUtau songs (USTX) or songs from other DAWs (DAWproject). Or drop them on the timeline.")}>
              {t("Import a file…")} <kbd>Ctrl+I</kbd>
            </button>
            <button type="button" className="chip" onClick={onOpen}>
              {t("Open a song…")} <kbd>Ctrl+O</kbd>
            </button>
          </div>
        </div>
      </div>

      {recent.length > 0 && (
        <div className="empty-song-recent">
          <h3>{t("Recent songs")}</h3>
          <ul>
            {recent.map((song) => (
              <li key={song.path}>
                <button type="button" className="recent-song" title={song.path} onClick={() => onOpenRecent(song.path)}>
                  <span className="recent-song-name">{song.name}</span>
                  <span className="recent-song-folder">{song.folder}</span>
                </button>
              </li>
            ))}
          </ul>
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
