import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { Gesture, PluginState } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { PresetBar } from "./PresetBar";

/**
 * Generic editor for any effect: one slider per parameter, so built-in effects
 * and (later) VST3 plugins work without custom panels. A drag is one undo step.
 */
export function EffectEditor({
  plugin,
  tracks,
  onClose,
  onNotice,
}: {
  plugin: PluginState;
  /** The song's tracks, for the sidechain key's names. */
  tracks: { id: string; name: string }[];
  onClose: () => void;
  onNotice: (m: string) => void;
}) {
  // Local values while dragging; the engine's state wins otherwise.
  const [local, setLocal] = useState<Record<string, number>>({});

  useEffect(() => setLocal({}), [plugin]);

  const setParam = (param: string, value: number, gesture: Gesture) => {
    setLocal((l) => ({ ...l, [param]: value }));
    send({ type: "plugin.setParam", id: plugin.id, param, value, gesture });
  };

  return (
    <Dialog
      title={plugin.name}
      onCancel={onClose}
      actions={[
        {
          label: plugin.enabled ? t("Bypass") : t("Turn On"),
          onClick: () => send({ type: "plugin.setEnabled", id: plugin.id, on: !plugin.enabled }),
        },
        { label: t("Done"), kind: "primary", onClick: onClose },
      ]}
    >
      <PresetBar plugin={plugin} onNotice={onNotice} />
      {plugin.key !== undefined && (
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
                {tracks.find((t) => t.id === id)?.name ?? t("Track")}
              </option>
            ))}
            {plugin.key && !(plugin.keySources ?? []).includes(plugin.key) && (
              <option value={plugin.key}>{tracks.find((t) => t.id === plugin.key)?.name ?? t("Track")}</option>
            )}
          </select>
        </label>
      )}
      <div className="effect-params" data-bypassed={!plugin.enabled}>
        {plugin.params.map((p) => {
          const value = local[p.id] ?? p.value;
          return (
            <label key={p.id} className="effect-param">
              <span className="effect-param-name">{p.name}</span>
              <input
                type="range"
                min={p.min}
                max={p.max}
                step={(p.max - p.min) / 1000 || 0.001}
                value={value}
                onPointerDown={() => setParam(p.id, value, "start")}
                onChange={(e) => setParam(p.id, Number(e.target.value), "update")}
                onPointerUp={(e) => setParam(p.id, Number((e.target as HTMLInputElement).value), "end")}
              />
              <span className="effect-param-value">{local[p.id] === undefined ? p.text : formatNumber(value)}</span>
            </label>
          );
        })}
      </div>
    </Dialog>
  );
}

function formatNumber(v: number) {
  return Math.abs(v) >= 100 ? v.toFixed(0) : Math.abs(v) >= 10 ? v.toFixed(1) : v.toFixed(2);
}
