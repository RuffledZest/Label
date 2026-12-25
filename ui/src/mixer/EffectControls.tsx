import { Range } from "../components/Range";
import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { Gesture, PluginState, ProjectState, TrackState } from "../bridge/protocol";
import { DrumPads } from "../drums/DrumPads";
import { useMidiControl } from "./midiControl";
import { EffectPanel, hasPanel } from "../effects/panels/EffectPanel";
import { ArpPanel } from "../arp/ArpPanel";
import { ChordsPanel } from "../chords/ChordsPanel";
import { SynthPanel } from "../synth/SynthPanel";
import { SamplerPanel } from "../sampler/SamplerPanel";
import { fromSlider, toSlider } from "./skew";

/**
 * Any effect's controls: its sidechain key, if it has one, and one slider per parameter, so
 * an instrument or effect works without a panel of its own. A drag is one undo step.
 */
export function EffectControls({ plugin, tracks, songKey, onNotice }: {
  plugin: PluginState;
  /** The song's tracks, for the sidechain key's names and the drum pads' track. */
  tracks: Pick<TrackState, "id" | "name" | "plugins">[];
  songKey: ProjectState["key"];
  onNotice: (m: string) => void;
}) {
  // Local values while dragging; the engine's state wins otherwise.
  const [local, setLocal] = useState<Record<string, number>>({});

  useEffect(() => setLocal({}), [plugin]);

  const setParam = (param: string, value: number, gesture: Gesture) => {
    setLocal((l) => ({ ...l, [param]: value }));
    send({ type: "plugin.setParam", id: plugin.id, param, value, gesture });
  };
  const trackId = tracks.find((track) => track.plugins.some((p) => p.id === plugin.id))?.id;
  const nameOf = (id: string) => tracks.find((track) => track.id === id)?.name ?? t("Track");

  if (plugin.type === "labelArpeggiator") return <ArpPanel plugin={plugin} />;
  if (plugin.type === "labelChords") return <ChordsPanel plugin={plugin} songKey={songKey} onNotice={onNotice} />;
  if (plugin.synth) return <SynthPanel plugin={plugin} synth={plugin.synth} onNotice={onNotice} />;

  return (
    <>
      {plugin.pads && <DrumPads plugin={plugin} pads={plugin.pads} trackId={trackId} onNotice={onNotice}><EffectPanel plugin={plugin} /></DrumPads>}
      {plugin.sound && <SamplerPanel plugin={plugin} sound={plugin.sound} trackId={trackId} onNotice={onNotice} />}
      {plugin.key != null && (
        <label className="effect-key">
          <span>{t("Key")}</span>
          <select
            value={plugin.key}
            title={t("Sidechain: another track's sound drives this effect (a compressor on the bass that ducks when the kick plays, or a gate that opens with it). The key track's level after its fader counts; muted, it still drives it (a silent trigger track).")}
            onChange={(e) => send({ type: "plugin.setKey", id: plugin.id, source: e.target.value || null }).then((r) => !r.ok && onNotice(r.error))}
          >
            <option value="">{t("None")}</option>
            {(plugin.keySources ?? []).map((id) => (
              <option key={id} value={id}>
                {nameOf(id)}
              </option>
            ))}
            {plugin.key && !(plugin.keySources ?? []).includes(plugin.key) && <option value={plugin.key}>{nameOf(plugin.key)}</option>}
          </select>
        </label>
      )}
      {hasPanel(plugin) && !plugin.pads && <EffectPanel plugin={plugin} />}
      {!hasPanel(plugin) && <div className="effect-params" data-bypassed={!plugin.enabled}>
        {plugin.params.map((p) => {
          const value = local[p.id] ?? p.value;
          return (
            <label key={p.id} className="effect-param">
              <span className="effect-param-name">{p.name}</span>
              <ParamSlider
                midiKey={`${plugin.id}/${p.id}`}
                name={`${plugin.name}: ${p.name}`}
                min={0}
                max={1}
                step={0.001}
                value={toSlider(p, value)}
                origin={p.min < 0 && p.max > 0 ? toSlider(p, 0) : 0}
                aria-valuetext={local[p.id] === undefined ? p.text : formatNumber(value)}
                onPointerDown={() => setParam(p.id, value, "start")}
                onChange={(e) => setParam(p.id, fromSlider(p, Number(e.target.value)), "update")}
                onPointerUp={() => setParam(p.id, local[p.id] ?? p.value, "end")}
              />
              <span className="effect-param-value">{local[p.id] === undefined ? p.text : formatNumber(value)}</span>
            </label>
          );
        })}
      </div>}
    </>
  );
}

/** A parameter's slider, which a MIDI keyboard's control can move. */
function ParamSlider({ midiKey, name, ...input }: { midiKey: string; name: string } & React.ComponentProps<typeof Range>) {
  return <Range {...useMidiControl(midiKey, name)} {...input} />;
}

function formatNumber(v: number) {
  return Math.abs(v) >= 100 ? v.toFixed(0) : Math.abs(v) >= 10 ? v.toFixed(1) : v.toFixed(2);
}
