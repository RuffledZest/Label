import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { EditingSettings as Settings } from "../bridge/protocol";

const TARGETS = [0, -0.1, -0.3, -1, -3, -6];

/** Settings → Editing: how audio clips behave when arranged (kept with the app, not the song). */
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

  if (!settings) return <p className="settings-loading">Reading editing settings…</p>;

  return (
    <>
      <label className="settings-row settings-check">
        <span>Overlaps</span>
        <span>
          <input type="checkbox" checked={settings.autoCrossfade} onChange={(e) => change({ autoCrossfade: e.target.checked })} />
          Crossfade overlapping audio clips
        </span>
      </label>
      <p className="settings-note">
        {settings.autoCrossfade
          ? "Where two audio clips on a track overlap, one fades out as the other fades in."
          : "Overlapping audio clips on a track both play over the overlap."}
      </p>

      <label className="settings-row settings-check">
        <span>Clip edges</span>
        <span>
          <input type="checkbox" checked={settings.edgeFades} onChange={(e) => change({ edgeFades: e.target.checked })} />
          Short fades so cuts never click
        </span>
      </label>
      <p className="settings-note">
        {settings.edgeFades
          ? "Every audio clip fades in and out over 5 ms, even with no fade drawn. The fade handles still show your own fades."
          : "Audio clips start and stop exactly at their edges. A cut in the middle of a sound can click."}
      </p>

      <label className="settings-row">
        <span>Normalize to</span>
        <select value={settings.normalizeDb} onChange={(e) => change({ normalizeDb: Number(e.target.value) })}>
          {(TARGETS.includes(settings.normalizeDb) ? TARGETS : [...TARGETS, settings.normalizeDb].sort((a, b) => b - a)).map((db) => (
            <option key={db} value={db}>
              {db === 0 ? "0 dB peak" : `${db} dB peak`}
            </option>
          ))}
        </select>
      </label>
      <p className="settings-note">Normalize (in an audio clip's menu) sets the clip's gain so its loudest moment reaches this level.</p>

      <label className="settings-row settings-check">
        <span>Tempo</span>
        <span>
          <input type="checkbox" checked={settings.offerTempo} onChange={(e) => change({ offerTempo: e.target.checked })} />
          Offer an imported file's tempo
        </span>
      </label>
      <p className="settings-note">
        {settings.offerTempo
          ? "When the first audio file goes into an empty song, Label listens for its tempo and offers to set the song to it."
          : "Importing never offers a tempo. Clip Tempo… (in an audio clip's menu) still shows what a file sounds like."}
      </p>
    </>
  );
}
