import { useEffect, useRef, useState } from "react";
import { send } from "../../bridge/client";
import type { Gesture, PluginParam, PluginState } from "../../bridge/protocol";
import { atOnce } from "../../components/gesture";
import { Knob } from "../../components/Knob";
import { t } from "../../i18n/i18n";
import { useMidiControl } from "../../mixer/midiControl";
import { compressedDb, type Compression, EQ, eqFreq, eqGain, eqPath, eqX, eqY, FILTER, filterPath, filterY, LEVELS, levelPath, levelX, levelY, ownCompressedDb } from "./curves";
import { DELAY_NOTES, EQ_BANDS, FILTER_KINDS, type KnobSpec, KNOBS, REDUCES } from "./knobs";
import { db, hz, plain, ratios, toDb } from "./scales";
import { Envelope } from "../../synth/EnvelopeShape";
import { ReductionMeter } from "./ReductionMeter";
import { Spectrum } from "./Spectrum";
import "./panels.css";

type Values = { param: string; value: number }[];
type SetValues = (values: Values, gesture: Gesture) => void;
type Params = Map<string, PluginParam>;

/** The EQ's curve is drawn for this rate; at another it differs a little in the top octave. */
const SAMPLE_RATE = 48000;

/** Whether an effect has a panel of its own (else: a slider for each parameter). */
export const hasPanel = (plugin: PluginState) => plugin.type === "4bandEq" || plugin.type in KNOBS;

/** One of Label's own effects: its knobs, with what it does to the sound drawn above where that helps. */
export function EffectPanel({ plugin }: { plugin: PluginState }) {
  // The user's own values while they drag; the engine's state wins otherwise.
  const [local, setLocal] = useState<Record<string, number>>({});
  useEffect(() => setLocal({}), [plugin]);

  const params: Params = new Map(plugin.params.map((p) => [p.id, local[p.id] === undefined ? p : { ...p, value: local[p.id] }]));
  const set: SetValues = (values, gesture) => {
    setLocal((l) => ({ ...l, ...Object.fromEntries(values.map((v) => [v.param, v.value])) }));
    void (values.length === 1
      ? send({ type: "plugin.setParam", id: plugin.id, ...values[0], gesture })
      : send({ type: "plugin.setParams", id: plugin.id, values, gesture }));
  };

  if (plugin.type === "4bandEq") return <EqPanel plugin={plugin} params={params} onSet={set} />;

  const choose = (param: string, value: number) => void send({ type: "plugin.setParam", id: plugin.id, param, value });
  const isOn = (param: string) => (params.get(param)?.value ?? 0) >= 0.5;
  const synced = plugin.type === "labelDelay" && isOn("sync");
  const freeze = plugin.type === "reverb" ? params.get("mode") : undefined;
  return (
    <div className="own-effect" data-bypassed={!plugin.enabled} data-effect-type={plugin.type}>
      {(plugin.type === "compressor" || plugin.type === "labelCompressor") && <Levels params={params} own={plugin.type === "labelCompressor"} onSet={set} />}
      {plugin.type === "labelSampler" && (
        <Envelope label={t("Volume envelope")} width={372} onSet={(param, value, gesture) => set([{ param: param.id, value }], gesture)}
          params={{ attack: params.get("attack")!, decay: params.get("decay")!, sustain: params.get("sustain")!, release: params.get("release")! }} />
      )}
      {plugin.type === "labelFilter" && <FilterCurve params={params} onSet={set} onChoose={choose} />}
      {plugin.type === "labelDelay" && (
        <div className="own-row">
          <div className="own-choices" role="radiogroup" aria-label={t("Time")}>
            <button type="button" role="radio" aria-checked={synced} title={t("The echoes keep to a note length, whatever the tempo")} onClick={() => choose("sync", 1)}>{t("Note")}</button>
            <button type="button" role="radio" aria-checked={!synced} title={t("The echoes are a set time apart")} onClick={() => choose("sync", 0)}>{t("Time")}</button>
          </div>
          {synced && (
            <select aria-label={t("Note")} value={Math.round(params.get("note")!.value)} onChange={(e) => choose("note", Number(e.target.value))}>
              {DELAY_NOTES.map((name, i) => <option key={name} value={i}>{t(name)}</option>)}
            </select>
          )}
          <button type="button" className="own-switch" aria-pressed={isOn("pingPong")} title={t("The echoes go left and right in turn")} onClick={() => choose("pingPong", isOn("pingPong") ? 0 : 1)}>
            {t("Ping-pong")}
          </button>
        </div>
      )}
      <div className="own-knobs">
        {KNOBS[plugin.type].map((spec) => (
          <ParamKnob key={spec.id} plugin={plugin} spec={spec} param={params.get(spec.id)} off={((spec.id === "input gain" || spec.id === "keyGain") && !plugin.key) || (spec.id === "time" && synced)} onSet={set} />
        ))}
        {freeze && (
          <button type="button" className="own-switch" aria-pressed={freeze.value >= 0.5} title={t("The sound in the room goes on for ever, and nothing new comes in")}
            onClick={() => void send({ type: "plugin.setParam", id: plugin.id, param: "mode", value: freeze.value >= 0.5 ? 0 : 1 })}>
            {t("Freeze")}
          </button>
        )}
      </div>
      {REDUCES.has(plugin.type) && <ReductionMeter id={plugin.id} />}
    </div>
  );
}

function ParamKnob({ plugin, spec, param, off, onSet }: { plugin: PluginState; spec: KnobSpec; param?: PluginParam; off?: boolean; onSet: SetValues }) {
  const name = t(spec.name);
  const midi = useMidiControl(param && `${plugin.id}/${param.id}`, `${plugin.name}: ${name}`);
  if (!param) return null;
  const at = (value: number) => spec.scale.at(param, value);
  return (
    <div className="own-knob" data-param={param.id} data-off={off || undefined}>
      <span aria-hidden="true">{name}</span>
      <Knob label={name} value={at(param.value)} min={0} max={1} reset={at(spec.normal)} origin={param.min < 0 && param.max > 0 ? at(0) : 0}
        format={(v) => spec.format(spec.scale.value(param, v))} onChange={(v, gesture) => onSet([{ param: param.id, value: spec.scale.value(param, v) }], gesture)} input={midi} />
    </div>
  );
}

/** The EQ: its curve with a point for each band (sideways: frequency, up and down: gain, scroll: how
    wide), and the chosen band's knobs. */
function EqPanel({ plugin, params, onSet }: { plugin: PluginState; params: Params; onSet: SetValues }) {
  const [chosen, setChosen] = useState(1);
  const drag = useRef<{ band: number; pointer: number; dx: number; dy: number; values: Values } | null>(null);
  const svg = useRef<SVGSVGElement>(null);
  const bands = EQ_BANDS.map((b) => {
    const [freq, gain, q] = b.params.map((id) => params.get(id)!);
    return { ...b, own: { freq, gain, q }, now: { kind: b.kind, freq: freq.value, gain: gain.value, q: q.value } };
  });
  const path = eqPath(bands.map((b) => b.now), SAMPLE_RATE);
  const band = bands[chosen];

  // Scrolling over a point makes its band wider or narrower. React's own wheel events can't keep
  // the panel from scrolling, so this one is the page's.
  const scroll = useRef<(e: WheelEvent) => void>(() => {});
  scroll.current = (e) => {
    const i = Number((e.target as Element).closest<SVGElement>("[data-band]")?.dataset.band ?? -1);
    if (i < 0 || !e.deltaY) return;
    e.preventDefault();
    const { q } = bands[i].own;
    onSet([{ param: q.id, value: Math.min(q.max, Math.max(q.min, q.value * (e.deltaY < 0 ? 1.12 : 1 / 1.12))) }], "update");
    setChosen(i);
  };
  useEffect(() => {
    const el = svg.current!;
    const wheel = (e: WheelEvent) => scroll.current(e);
    el.addEventListener("wheel", wheel, { passive: false });
    return () => el.removeEventListener("wheel", wheel);
  }, []);

  const pointAt = (e: React.PointerEvent) => {
    const box = svg.current!.getBoundingClientRect();
    return { x: ((e.clientX - box.left) * EQ.width) / box.width, y: ((e.clientY - box.top) * EQ.height) / box.height };
  };
  const finish = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    drag.current = null;
    onSet(d.values, "end");
  };

  return (
    <div className="own-effect eq" data-bypassed={!plugin.enabled} data-effect-type={plugin.type}>
      <svg ref={svg} className="own-curve eq-curve" viewBox={`0 0 ${EQ.width} ${EQ.height}`} role="img" aria-label={t("What the EQ does to each frequency")}
        onPointerMove={(e) => {
          const d = drag.current;
          if (d?.pointer !== e.pointerId) return;
          const at = pointAt(e), { freq, gain } = bands[d.band].own;
          const level = Math.min(gain.max, Math.max(gain.min, eqGain(at.y - d.dy)));
          d.values = [
            { param: freq.id, value: Math.min(freq.max, Math.max(freq.min, eqFreq(at.x - d.dx))) },
            { param: gain.id, value: Math.abs(level) < 0.35 ? 0 : level }, // 0 dB is easy to find again
          ];
          onSet(d.values, "update");
        }}
        onPointerUp={finish} onPointerCancel={finish}>
        <g className="own-grid">
          {[100, 1000, 10000].map((f) => <line key={f} x1={eqX(f)} x2={eqX(f)} y1="0" y2={EQ.height} />)}
          {[12, -12].map((g) => <line key={g} x1="0" x2={EQ.width} y1={eqY(g)} y2={eqY(g)} />)}
          <line className="own-zero" x1="0" x2={EQ.width} y1={EQ.height / 2} y2={EQ.height / 2} />
          {[[100, "100"], [1000, "1k"], [10000, "10k"]].map(([f, text]) => <text key={text} x={eqX(Number(f)) + 3} y={EQ.height - 4}>{text}</text>)}
          <text x="3" y={eqY(12) - 3}>+12</text>
          <text x="3" y={eqY(-12) - 3}>−12</text>
        </g>
        <Spectrum id={plugin.id} />
        <path className="own-fill" d={`${path}L${EQ.width} ${EQ.height / 2}L0 ${EQ.height / 2}Z`} />
        <path className="own-line" d={path} />
        {bands.map((b, i) => {
          const x = Math.min(EQ.width - 8, Math.max(8, eqX(b.now.freq))), y = eqY(b.now.gain);
          return (
            <g key={b.id} className="own-point" data-band={i} data-chosen={i === chosen || undefined} data-flat={b.now.gain === 0 || undefined}
              onPointerDown={(e) => {
                if (e.button !== 0) return;
                e.preventDefault();
                svg.current!.setPointerCapture(e.pointerId);
                const at = pointAt(e), { freq, gain } = b.own;
                const values = [{ param: freq.id, value: freq.value }, { param: gain.id, value: gain.value }];
                drag.current = { band: i, pointer: e.pointerId, dx: at.x - x, dy: at.y - y, values };
                setChosen(i);
                onSet(values, "start");
              }}
              onDoubleClick={() => atOnce((g) => onSet([{ param: b.own.gain.id, value: 0 }], g))}>
              <title>{`${t(b.name)}: ${hz(b.now.freq)}, ${db(b.now.gain)}\n${t("Drag to move it, scroll to make it wider or narrower, double-click for 0 dB")}`}</title>
              <circle className="own-point-area" cx={x} cy={y} r="13" />
              <circle className="own-point-dot" cx={x} cy={y} r="7.5" />
              <text x={x} y={y + 3.2}>{i + 1}</text>
            </g>
          );
        })}
      </svg>
      <div className="eq-band">
        <div className="eq-bands" role="radiogroup" aria-label={t("Band")}>
          {bands.map((b, i) => (
            <button key={b.id} type="button" role="radio" aria-checked={i === chosen} data-flat={b.now.gain === 0 || undefined} onClick={() => setChosen(i)}>{t(b.name)}</button>
          ))}
        </div>
        <div className="own-knobs">
          <ParamKnob plugin={plugin} spec={{ id: band.params[0], name: "Frequency", format: hz, normal: band.normal[0], scale: ratios }} param={band.own.freq} onSet={onSet} />
          <ParamKnob plugin={plugin} spec={{ id: band.params[1], name: "Gain", format: db, normal: 0, scale: plain }} param={band.own.gain} onSet={onSet} />
          <ParamKnob plugin={plugin} spec={{ id: band.params[2], name: "Q", format: (v) => v.toFixed(2), normal: band.normal[2], scale: ratios }} param={band.own.q} onSet={onSet} />
        </div>
      </div>
    </div>
  );
}

/** The filter: its kind and slope, and its curve, whose point is dragged for cutoff and resonance. */
function FilterCurve({ params, onSet, onChoose }: { params: Params; onSet: SetValues; onChoose: (param: string, value: number) => void }) {
  const drag = useRef<{ pointer: number; x: number; y: number; from: { x: number; resonance: number }; values: Values } | null>(null);
  const cutoff = params.get("cutoff")!, resonance = params.get("resonance")!, kind = Math.round(params.get("kind")!.value), steep = params.get("slope")!.value >= 0.5;
  const path = filterPath({ kind, cutoff: cutoff.value, resonance: resonance.value, steep }, SAMPLE_RATE);
  const HIGHEST = EQ.height - 14, REACH = EQ.height - 28; // resonance: from the bottom to the top of the drawing
  const x = Math.min(EQ.width - 8, Math.max(8, eqX(cutoff.value))), y = HIGHEST - REACH * resonance.value;

  const finish = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    drag.current = null;
    onSet(d.values, "end");
  };

  return (
    <div className="filter">
      <div className="own-row">
        <div className="own-choices" role="radiogroup" aria-label={t("Filter")}>
          {FILTER_KINDS.map((name, i) => <button key={name} type="button" role="radio" aria-checked={i === kind} onClick={() => onChoose("kind", i)}>{t(name)}</button>)}
        </div>
        <select aria-label={t("Slope")} value={steep ? 1 : 0} onChange={(e) => onChoose("slope", Number(e.target.value))}>
          <option value={0}>12 dB</option>
          <option value={1}>24 dB</option>
        </select>
      </div>
      <svg className="own-curve" viewBox={`0 0 ${EQ.width} ${EQ.height}`} role="img" aria-label={t("What the filter does to each frequency")}
        onPointerMove={(e) => {
          const d = drag.current;
          if (d?.pointer !== e.pointerId) return;
          const scale = EQ.width / e.currentTarget.getBoundingClientRect().width;
          d.values = [
            { param: "cutoff", value: Math.min(cutoff.max, Math.max(cutoff.min, eqFreq(d.from.x + (e.clientX - d.x) * scale))) },
            { param: "resonance", value: Math.min(1, Math.max(0, d.from.resonance - ((e.clientY - d.y) * scale) / REACH)) },
          ];
          onSet(d.values, "update");
        }}
        onPointerUp={finish} onPointerCancel={finish}>
        <g className="own-grid">
          {[100, 1000, 10000].map((f) => <line key={f} x1={eqX(f)} x2={eqX(f)} y1="0" y2={EQ.height} />)}
          {[-24].map((g) => <line key={g} x1="0" x2={EQ.width} y1={filterY(g)} y2={filterY(g)} />)}
          <line className="own-zero" x1="0" x2={EQ.width} y1={filterY(0)} y2={filterY(0)} />
          {[[100, "100"], [1000, "1k"], [10000, "10k"]].map(([f, text]) => <text key={text} x={eqX(Number(f)) + 3} y={EQ.height - 4}>{text}</text>)}
        </g>
        <path className="own-fill" d={`${path}L${EQ.width} ${filterY(FILTER.bottom)}L0 ${filterY(FILTER.bottom)}Z`} />
        <path className="own-line" d={path} />
        <g className="own-point"
          onPointerDown={(e) => {
            if (e.button !== 0) return;
            e.preventDefault();
            e.currentTarget.ownerSVGElement!.setPointerCapture(e.pointerId);
            const values = [{ param: "cutoff", value: cutoff.value }, { param: "resonance", value: resonance.value }];
            drag.current = { pointer: e.pointerId, x: e.clientX, y: e.clientY, from: { x: eqX(cutoff.value), resonance: resonance.value }, values };
            onSet(values, "start");
          }}>
          <title>{t("Drag sideways for the cutoff, up for resonance")}</title>
          <circle className="own-point-area" cx={x} cy={y} r="13" />
          <circle className="own-point-dot" cx={x} cy={y} r="6" />
        </g>
      </svg>
    </div>
  );
}

/** What the compressor makes of each level: its threshold is taken hold of on the line. */
function Levels({ params, own, onSet }: { params: Params; own: boolean; onSet: SetValues }) {
  const drag = useRef<{ pointer: number; x: number; from: number; value: number } | null>(null);
  const threshold = params.get("threshold")!;
  const value = (id: string) => params.get(id)?.value ?? 0;
  // Label's own keeps its threshold in dB; Tracktion's, in older songs, as a gain.
  const at = own ? threshold.value : toDb(threshold.value);
  const settings: Compression = { threshold: at, ratio: value("ratio"), knee: value("knee"), output: value("output"), mix: value("mix") };
  const out = (level: number) => (own ? ownCompressedDb(level, settings) : compressedDb(level, threshold.value, value("ratio"), value("output gain")));
  const path = levelPath(out);
  const x = levelX(Math.max(LEVELS.min, at)), y = levelY(out(at));

  const finish = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    drag.current = null;
    onSet([{ param: "threshold", value: d.value }], "end");
  };

  return (
    <svg className="own-curve levels-curve" viewBox={`0 0 ${LEVELS.size} ${LEVELS.size}`} role="img" aria-label={t("The level that comes out for each level that goes in")}
      onPointerMove={(e) => {
        const d = drag.current;
        if (d?.pointer !== e.pointerId) return;
        const moved = ((e.clientX - d.x) * -LEVELS.min) / e.currentTarget.getBoundingClientRect().width;
        d.value = Math.min(threshold.max, Math.max(threshold.min, own ? d.from + moved : 10 ** ((d.from + moved) / 20)));
        onSet([{ param: "threshold", value: d.value }], "update");
      }}
      onPointerUp={finish} onPointerCancel={finish}>
      <g className="own-grid">
        {[-36, -24, -12].map((d) => <path key={d} d={`M${levelX(d)} 0V${LEVELS.size}M0 ${levelY(d)}H${LEVELS.size}`} />)}
        <path className="own-zero" d={`M0 ${LEVELS.size}L${LEVELS.size} 0`} />
      </g>
      <path className="own-line" d={path} />
      <g className="own-point levels-point"
        onPointerDown={(e) => {
          if (e.button !== 0) return;
          e.preventDefault();
          e.currentTarget.ownerSVGElement!.setPointerCapture(e.pointerId);
          drag.current = { pointer: e.pointerId, x: e.clientX, from: at, value: threshold.value };
          onSet([{ param: "threshold", value: threshold.value }], "start");
        }}>
        <title>{t("Threshold")}</title>
        <circle className="own-point-area" cx={x} cy={y} r="13" />
        <circle className="own-point-dot" cx={x} cy={y} r="5" />
      </g>
    </svg>
  );
}
