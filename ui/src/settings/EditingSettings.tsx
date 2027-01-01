import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { EditingSettings as Settings } from "../bridge/protocol";
import { keptMegabytes } from "./keptSize";

const TARGETS = [0, -0.1, -0.3, -1, -3, -6];

/** Settings → Editing: how audio clips behave when arranged, and what voices keep (kept with the app, not the song). */
export function EditingSettings({ onError }: { onError: (message: string) => void }) {
  const [settings, setSettings] = useState<Settings | null>(null);

  useEffect(() => {
    void send({ type: "editing.settings" }).then((r) => {
      if (r.ok) setSettings(r);
    });
  }, []);

  const change = async (patch: Partial<Settings>) => {
    setSettings((s) => (s ? { ...s, ...patch } : s));
    const reply = await send({ type: "editing.set", ...patch });
    if (reply.ok) setSettings(reply);
    else onError(reply.error);
  };

  if (!settings) return <p className="settings-loading">{t("Reading editing settings…")}</p>;

  return (
    <>
      <label className="settings-row settings-check">
        <span>{t("Overlaps")}</span>
        <span>
          <input type="checkbox" checked={settings.autoCrossfade} onChange={(e) => change({ autoCrossfade: e.target.checked })} />
          {t("Crossfade overlapping audio clips")}
        </span>
      </label>
      <p className="settings-note">
        {settings.autoCrossfade
          ? t("Where two audio clips on a track overlap, one fades out as the other fades in.")
          : t("Overlapping audio clips on a track both play over the overlap.")}
      </p>

      <label className="settings-row settings-check">
        <span>{t("Clip edges")}</span>
        <span>
          <input type="checkbox" checked={settings.edgeFades} onChange={(e) => change({ edgeFades: e.target.checked })} />
          {t("Short fades so cuts never click")}
        </span>
      </label>
      <p className="settings-note">
        {settings.edgeFades
          ? t("Every audio clip fades in and out over 5 ms, even with no fade drawn. The fade handles still show your own fades.")
          : t("Audio clips start and stop exactly at their edges. A cut in the middle of a sound can click.")}
      </p>

      <label className="settings-row">
        <span>{t("Normalize to")}</span>
        <select value={settings.normalizeDb} onChange={(e) => change({ normalizeDb: Number(e.target.value) })}>
          {(TARGETS.includes(settings.normalizeDb) ? TARGETS : [...TARGETS, settings.normalizeDb].sort((a, b) => b - a)).map((db) => (
            <option key={db} value={db}>
              {t("{db} dB peak", { db })}
            </option>
          ))}
        </select>
      </label>
      <p className="settings-note">{t("Normalize (in an audio clip's menu) sets the clip's gain so its loudest moment reaches this level.")}</p>

      <label className="settings-row settings-check">
        <span>{t("Tempo")}</span>
        <span>
          <input type="checkbox" checked={settings.offerTempo} onChange={(e) => change({ offerTempo: e.target.checked })} />
          {t("Offer an imported file's tempo")}
        </span>
      </label>
      <p className="settings-note">
        {settings.offerTempo
          ? t("When the first audio file goes into an empty song, Label listens for its tempo and offers to set the song to it.")
          : t("Importing never offers a tempo. Clip Tempo… (in an audio clip's menu) still shows what a file sounds like.")}
      </p>

      <label className="settings-row settings-check">
        <span>{t("DiffSinger voices")}</span>
        <span>
          <input type="checkbox" checked={settings.keepSung} onChange={(e) => change({ keepSung: e.target.checked })} />
          {t("Keep what they sang on this computer")}
        </span>
      </label>
      <p className="settings-note">
        {settings.keepSung
          ? t("Songs open already sung. Uses {size} MB of up to 1 GB; turn this off to free it.", { size: keptMegabytes(settings.sungBytes) })
          : t("They sing a song again each time you open it.")}
      </p>

      <label className="settings-row settings-check">
        <span>{t("Your plugins")}</span>
        <span>
          <input type="checkbox" checked={settings.keepTracks} onChange={(e) => change({ keepTracks: e.target.checked })} />
          {t("Keep the sound of tracks that use them")}
        </span>
      </label>
      <p className="settings-note">
        {settings.keepTracks
          ? t("If a plugin is missing when a song opens, its track plays as it did. Tracks with heavy plugins also play their kept sound until you edit them. Made after a save, while Label is idle; up to 1 GB in the song's folder.")
          : t("If a plugin is missing when a song opens, its track plays without it.")}
      </p>
    </>
  );
}
