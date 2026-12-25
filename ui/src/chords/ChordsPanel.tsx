import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { PluginState, ProjectState } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { chordName } from "../pianoroll/chordNames";
import { CHORDS } from "../pianoroll/noteTools";
import { KeyPicker } from "../pitch/KeyPicker";
import { scaleOfKey } from "../pitch/pitch";
import type { Set } from "../synth/EnvelopeShape";
import { SynthKnob } from "../synth/SynthPanel";
import { seconds } from "../synth/format";
import "../arp/arp.css";
import "./chords.css";

/** How a chord lies on the keyboard, by the engine's numbers (engine/dsp/Chords). */
const shapes = () => [t("Root at the bottom"), t("First inversion"), t("Second inversion"), t("Close together")];

/** One key plays a whole chord: which one, how it lies, and the song's key it follows. */
export function ChordsPanel({ plugin, songKey, onNotice }: { plugin: PluginState; songKey: ProjectState["key"]; onNotice: (m: string) => void }) {
  // The user's own values while they drag; the engine's state wins otherwise.
  const [local, setLocal] = useState<Record<string, number>>({});
  useEffect(() => setLocal({}), [plugin]);
  const params = new Map(plugin.params.map((p) => [p.id, local[p.id] === undefined ? p : { ...p, value: local[p.id] }]));
  const at = (id: string) => Math.round(params.get(id)?.value ?? 0);

  const set: Set = (param, value, gesture) => {
    setLocal((l) => ({ ...l, [param.id]: value }));
    void send({ type: "plugin.setParam", id: plugin.id, param: param.id, value, gesture });
  };
  const choose = (param: string, value: number) => void send({ type: "plugin.setParam", id: plugin.id, param, value });
  const strum = params.get("strum");
  const chord = CHORDS[at("chord")] ?? CHORDS[0];

  return (
    <div className="arp chords synth" data-bypassed={!plugin.enabled}>
      <label>
        <span>{t("Chord")}</span>
        <select value={at("chord")} onChange={(e) => choose("chord", Number(e.target.value))}>
          {CHORDS.map((c, i) => <option key={c.id} value={i}>{chordName(c.id)}</option>)}
        </select>
      </label>
      <label>
        <span>{t("Shape")}</span>
        <select value={at("shape")} disabled={chord.id === "octave"} title={t("Close together keeps the notes near each other from one chord to the next")}
          onChange={(e) => choose("shape", Number(e.target.value))}>
          {shapes().map((name, i) => <option key={name} value={i}>{name}</option>)}
        </select>
      </label>
      {"inKey" in chord && (
        <div className="chords-key">
          <span>{t("Song's key")}</span>
          <KeyPicker scale={scaleOfKey(songKey)} keyTitle={t("The song's key: its chords follow it")} scaleTitle={t("The song's key: its chords follow it")} onNotice={onNotice} />
          {!songKey && <p>{t("The song has no key yet, so these are C major's chords.")}</p>}
        </div>
      )}
      <div className="arp-row">
        <div className="synth-knobs">
          {strum && <SynthKnob plugin={plugin} param={strum} name={t("Strum")} format={seconds} normal={0} off={false} onSet={set} />}
        </div>
        <button type="button" className="synth-switch arp-hold" aria-pressed={at("bass") === 1} title={t("Plays the note you press an octave lower as well")}
          onClick={() => choose("bass", at("bass") === 1 ? 0 : 1)}>
          {t("Bass note")}
        </button>
      </div>
    </div>
  );
}
