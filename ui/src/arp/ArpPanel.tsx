import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import type { PluginState } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { type Set } from "../synth/EnvelopeShape";
import { SynthKnob } from "../synth/SynthPanel";
import { share } from "../synth/format";
import { ORDERS, RATES } from "./choices";
import "./arp.css";

/** The arpeggiator: how fast and in which order it plays the notes of a chord. */
export function ArpPanel({ plugin }: { plugin: PluginState }) {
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
  const knob = (id: string, name: string, normal: number) => {
    const param = params.get(id);
    return param && <SynthKnob plugin={plugin} param={param} name={name} format={share} normal={normal} off={false} onSet={set} />;
  };
  const order = ORDERS[at("order")] ?? ORDERS[0];

  return (
    <div className="arp synth" data-bypassed={!plugin.enabled}>
      <div className="arp-orders synth-waves" role="radiogroup" aria-label={t("Order")}>
        {ORDERS.map((o, i) => (
          <button key={o.name} type="button" role="radio" aria-checked={o === order} aria-label={t(o.name)} title={t(o.name)} onClick={() => choose("order", i)}>
            <svg viewBox="0 0 28 18" aria-hidden="true">
              {o.dots.map(([x, y], k) => <rect key={k} x={x} y={y} width="4" height="2.5" rx="1" />)}
            </svg>
          </button>
        ))}
        <span className="arp-order-name">{t(order.name)}</span>
      </div>
      <div className="arp-row">
        <label>
          {t("Rate")}
          <select value={at("rate")} onChange={(e) => choose("rate", Number(e.target.value))}>
            {RATES.map((name, i) => <option key={name} value={i}>{t(name)}</option>)}
          </select>
        </label>
        <div className="synth-modes" role="radiogroup" aria-label={t("Octaves")}>
          <span>{t("Octaves")}</span>
          {[1, 2, 3, 4].map((n) => (
            <button key={n} type="button" role="radio" aria-checked={at("octaves") === n} onClick={() => choose("octaves", n)}>{n}</button>
          ))}
        </div>
      </div>
      <div className="arp-row">
        <div className="synth-knobs">
          {knob("gate", t("Length"), 0.6)}
          {knob("swing", t("Swing"), 0)}
        </div>
        <button type="button" className="synth-switch arp-hold" aria-pressed={at("hold") === 1} title={t("The chord goes on after its keys are let go, until you play another")}
          onClick={() => choose("hold", at("hold") === 1 ? 0 : 1)}>
          {t("Hold")}
        </button>
      </div>
    </div>
  );
}
