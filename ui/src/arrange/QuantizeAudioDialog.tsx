import { useState, useSyncExternalStore } from "react";
import { send } from "../bridge/client";
import type { ClipState, ProjectState } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";
import { askToQuantize, AUDIO_GRIDS, audioClips, quantizeAsked } from "./quantizeAudio";

type Props = { onNotice: (message: string) => void };

/** Audio clips' Quantize Audio…: the grid their hits go to, and how far of the way. */
export function QuantizeAudioDialog({ project, onNotice }: Props & { project: ProjectState }) {
  const asked = useSyncExternalStore(quantizeAsked.subscribe, quantizeAsked.current);
  const clips = asked.length ? audioClips(project, asked) : [];
  return clips.length ? <Settings clips={clips} onNotice={onNotice} /> : null;
}

/** What was chosen last, until Label closes. */
let last = { grid: 3, strength: 100 };

function Settings({ clips, onNotice }: Props & { clips: ClipState[] }) {
  const [grid, setGrid] = useState(last.grid);
  const [strength, setStrength] = useState(last.strength);
  const [working, setWorking] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const close = () => askToQuantize([]);
  const nameOf = (g: (typeof AUDIO_GRIDS)[number]) => (g.triplet ? t("{size} triplet", { size: g.name }) : g.name);

  const apply = async () => {
    last = { grid, strength };
    setWorking(true);
    setError(null);
    const r = await send({ type: "clip.quantize", ids: clips.map((c) => c.id), step: AUDIO_GRIDS[grid].step, strength: strength / 100 });
    setWorking(false);
    if (!r.ok) return setError(r.error);
    close();
    const what = { count: r.hits, grid: nameOf(AUDIO_GRIDS[grid]), ms: Math.round(r.furthest * 1000) };
    if (!r.changed) onNotice(t("The hits are on the {grid} grid already.", what));
    else onNotice(r.hits === 1 ? t("Quantized 1 hit to {grid}: it moved {ms} ms.", what) : t("Quantized {count} hits to {grid}: the furthest moved {ms} ms.", what));
  };

  return (
    <Dialog
      title={t("Quantize Audio")}
      onCancel={close}
      actions={[
        { label: t("Cancel"), onClick: close },
        { label: working ? t("Listening for the hits…") : t("Quantize"), kind: "primary", disabled: working, onClick: () => void apply() },
      ]}
    >
      <div className="clip-stretch-grid">
        <label className="clip-tempo-field clip-stretch-field">
          <span>{t("Grid")}</span>
          <select value={grid} disabled={working} onChange={(e) => setGrid(Number(e.target.value))}>
            {AUDIO_GRIDS.map((g, i) => <option key={i} value={i}>{nameOf(g)}</option>)}
          </select>
        </label>
        <label className="clip-tempo-field clip-stretch-field">
          <span>{t("Strength")}</span>
          <span className="clip-stretch-input">
            <input type="range" min={10} max={100} step={5} value={strength} disabled={working} onChange={(e) => setStrength(Number(e.target.value))} />
            <span>{strength}%</span>
          </span>
        </label>
      </div>
      <p className="clip-tempo-note" role="status">
        {error ??
          (clips.length === 1
            ? t("Label finds the hits in {name} and pulls each to the grid with a warp marker. Nothing is cut.", { name: clips[0].name })
            : t("Label finds the hits in all {count} clips and pulls them to the grid together, so microphones on one drum kit stay in step. Nothing is cut.", { count: clips.length }))}
      </p>
    </Dialog>
  );
}
