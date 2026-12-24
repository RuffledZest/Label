import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { Gesture, PluginParam, PluginState, SynthSound } from "../bridge/protocol";
import { Knob } from "../components/Knob";
import { t } from "../i18n/i18n";
import { useMidiControl } from "../mixer/midiControl";
import { fromSlider, toSlider } from "../mixer/skew";
import { dragged, envelopePath, type EnvelopeParams, handles, HEIGHT, type Stage, WIDTH } from "./envelope";
import { DELAYS, FILTERS, MODES, POLY, SQUARE, WAVES } from "./choices";
import { cents, decibels, hertz, milliseconds, noteHertz, panned, percent, seconds, semitones, share, signedShare } from "./format";
import "./synth.css";

export type Set = (param: PluginParam, value: number, gesture: Gesture) => void;

/** The built-in synth: its oscillators, filter, envelopes and effects, each with its own knobs. */
export function SynthPanel({ plugin, synth, onNotice }: { plugin: PluginState; synth: SynthSound; onNotice: (m: string) => void }) {
  // The user's own values while they drag; the engine's state wins otherwise.
  const [local, setLocal] = useState<Record<string, number>>({});
  useEffect(() => setLocal({}), [plugin]);
  const [osc, setOsc] = useState(1);

  const params = new Map(plugin.params.map((p) => [p.id, local[p.id] === undefined ? p : { ...p, value: local[p.id] }]));
  const set: Set = (param, value, gesture) => {
    setLocal((l) => ({ ...l, [param.id]: value }));
    void send({ type: "plugin.setParam", id: plugin.id, param: param.id, value, gesture });
  };
  const choose = (key: string, value: number | boolean) => void send({ type: "plugin.setSynth", id: plugin.id, key, value }).then((r) => !r.ok && onNotice(r.error));

  const knob = (id: string, name: string, format: (v: number) => string, normal: number, off = false) => {
    const param = params.get(id);
    return param && <SynthKnob key={id} plugin={plugin} param={param} name={name} format={format} normal={normal} off={off} onSet={set} />;
  };
  const envelope = (kind: "amp" | "filter"): EnvelopeParams | null => {
    const [attack, decay, sustain, release] = ["Attack", "Decay", "Sustain", "Release"].map((s) => params.get(kind + s));
    return attack && decay && sustain && release ? { attack, decay, sustain, release } : null;
  };
  const amp = envelope("amp"), filterEnvelope = envelope("filter");
  const wave = synth.waves[osc - 1], silent = wave === 0;
  const filterOff = synth.filter === 0;

  return (
    <div className="synth" data-bypassed={!plugin.enabled}>
      <section className="synth-part" data-part="oscillators">
        <header>
          <h3>{t("Oscillators")}</h3>
          <div className="synth-tabs" role="tablist" aria-label={t("Oscillators")}>
            {synth.waves.map((w, i) => (
              <button key={i} type="button" role="tab" aria-selected={osc === i + 1} data-off={w === 0 || undefined}
                aria-label={t("Oscillator {number}", { number: i + 1 })} onClick={() => setOsc(i + 1)}>
                {i + 1}
                <Wave id={w} />
              </button>
            ))}
          </div>
        </header>
        <div className="synth-waves" role="radiogroup" aria-label={t("Wave")}>
          <button type="button" role="radio" aria-checked={silent} onClick={() => choose(`wave${osc}`, 0)}>{t("Off")}</button>
          {WAVES.map((w) => (
            <button key={w.id} type="button" role="radio" aria-checked={wave === w.id} aria-label={t(w.name)} title={t(w.name)} onClick={() => choose(`wave${osc}`, w.id)}>
              <Wave id={w.id} />
            </button>
          ))}
          <label className="synth-voices" title={t("How many copies of the wave sound together, spread apart by Detune and Spread")}>
            {t("Voices")}
            <select value={synth.voices[osc - 1]} disabled={silent} onChange={(e) => choose(`voices${osc}`, Number(e.target.value))}>
              {[1, 2, 3, 4, 5, 6, 7, 8].map((n) => <option key={n}>{n}</option>)}
            </select>
          </label>
        </div>
        <div className="synth-knobs">
          {knob(`level${osc}`, t("Level"), decibels, 0, silent)}
          {knob(`tune${osc}`, t("Tune"), semitones, 0, silent)}
          {knob(`fineTune${osc}`, t("Fine"), cents, 0, silent)}
          {knob(`pulseWidth${osc}`, t("Width"), share, 0.5, wave !== SQUARE)}
          {knob(`detune${osc}`, t("Detune"), (v) => share(v * 2), 0, silent || synth.voices[osc - 1] < 2)}
          {knob(`spread${osc}`, t("Spread"), percent, 0, silent || synth.voices[osc - 1] < 2)}
          {knob(`pan${osc}`, t("Pan"), panned, 0, silent)}
        </div>
      </section>

      <section className="synth-part" data-part="filter">
        <header>
          <h3>{t("Filter")}</h3>
          <select aria-label={t("Filter")} value={synth.filter} onChange={(e) => choose("filter", Number(e.target.value))}>
            {FILTERS.map((name, i) => <option key={i} value={i}>{t(name)}</option>)}
          </select>
          <select aria-label={t("Slope")} value={synth.slope} disabled={filterOff} onChange={(e) => choose("slope", Number(e.target.value))}>
            <option value={12}>12 dB</option>
            <option value={24}>24 dB</option>
          </select>
        </header>
        {filterEnvelope && <Envelope label={t("Filter envelope")} params={filterEnvelope} off={filterOff} onSet={set} />}
        <div className="synth-knobs">
          {knob("filterFreq", t("Cutoff"), noteHertz, 100, filterOff)}
          {knob("filterResonance", t("Resonance"), percent, 0, filterOff)}
          {knob("filterAmount", t("Envelope"), signedShare, 0, filterOff)}
          {knob("filterKey", t("Key"), percent, 0, filterOff)}
          {knob("filterVelocity", t("Velocity"), percent, 0, filterOff)}
        </div>
      </section>

      <section className="synth-part" data-part="amp">
        <header>
          <h3>{t("Volume envelope")}</h3>
        </header>
        {amp && <Envelope label={t("Volume envelope")} params={amp} onSet={set} />}
        <div className="synth-knobs">
          {knob("ampAttack", t("Attack"), seconds, 0.005)}
          {knob("ampDecay", t("Decay"), seconds, 0.3)}
          {knob("ampSustain", t("Sustain"), percent, 80)}
          {knob("ampRelease", t("Release"), seconds, 0.2)}
          {knob("ampVelocity", t("Velocity"), percent, 100)}
        </div>
      </section>

      <section className="synth-part" data-part="output">
        <header>
          <h3>{t("Playing")}</h3>
        </header>
        <div className="synth-modes" role="radiogroup" aria-label={t("Playing")}>
          {MODES.map((m) => (
            <button key={m.id} type="button" role="radio" aria-checked={synth.mode === m.id} title={t(m.what)} onClick={() => choose("mode", m.id)}>{t(m.name)}</button>
          ))}
        </div>
        <div className="synth-knobs">
          {knob("legato", t("Glide"), milliseconds, 0, synth.mode === POLY)}
          {knob("masterLevel", t("Output"), decibels, -12)}
        </div>
      </section>

      <section className="synth-part" data-part="effects">
        <header>
          <h3>{t("Effects")}</h3>
        </header>
        <div className="synth-effects">
          <Effect id="Drive" name={t("Drive")} on={synth.distortion} onToggle={(on) => choose("distortion", on)}>
            {knob("distortion", t("Amount"), share, 0.2, !synth.distortion)}
          </Effect>
          <Effect id="Chorus" name={t("Chorus")} on={synth.chorus} onToggle={(on) => choose("chorus", on)}>
            {knob("chorusMix", t("Mix"), share, 0.35, !synth.chorus)}
            {knob("chorusSpeed", t("Speed"), hertz, 1, !synth.chorus)}
            {knob("chorusDepth", t("Depth"), milliseconds, 3, !synth.chorus)}
          </Effect>
          <Effect id="Delay" name={t("Delay")} on={synth.delay} onToggle={(on) => choose("delay", on)}
            extra={
              <select aria-label={t("Delay time")} value={synth.delayBeats} disabled={!synth.delay} onChange={(e) => choose("delayBeats", Number(e.target.value))}>
                {!DELAYS.some((d) => d.beats === synth.delayBeats) && <option value={synth.delayBeats}>{synth.delayBeats}</option>}
                {DELAYS.map((d) => <option key={d.beats} value={d.beats}>{t(d.name)}</option>)}
              </select>
            }>
            {knob("delayMix", t("Mix"), share, 0.2, !synth.delay)}
            {knob("delayFeedback", t("Feedback"), decibels, -10, !synth.delay)}
          </Effect>
          <Effect id="Reverb" name={t("Reverb")} on={synth.reverb} onToggle={(on) => choose("reverb", on)}>
            {knob("reverbMix", t("Mix"), share, 0.2, !synth.reverb)}
            {knob("reverbSize", t("Size"), share, 0.6, !synth.reverb)}
            {knob("reverbDamping", t("Damping"), share, 0, !synth.reverb)}
          </Effect>
        </div>
      </section>
    </div>
  );
}

const Wave = ({ id }: { id: number }) => (
  <svg className="synth-wave" viewBox="0 0 20 12" aria-hidden="true">
    <path d={WAVES.find((w) => w.id === id)?.path ?? "M2 6h16"} />
  </svg>
);

/** One of its parameters as a knob with its name above. `off`: turning it changes nothing now. */
export function SynthKnob({ plugin, param, name, format, normal, off, onSet }: { plugin: PluginState; param: PluginParam; name: string; format: (v: number) => string; normal: number; off: boolean; onSet: Set }) {
  const midi = useMidiControl(`${plugin.id}/${param.id}`, `${plugin.name}: ${param.name}`);
  return (
    <div className="synth-knob" data-param={param.id} data-off={off || undefined}>
      <span aria-hidden="true">{name}</span>
      <Knob label={name} value={toSlider(param, param.value)} min={0} max={1} reset={toSlider(param, normal)} origin={param.min < 0 && param.max > 0 ? 0.5 : 0}
        format={(at) => format(fromSlider(param, at))} onChange={(at, gesture) => onSet(param, fromSlider(param, at), gesture)} input={midi} />
    </div>
  );
}

function Effect({ id, name, on, onToggle, extra, children }: { id: string; name: string; on: boolean; onToggle: (on: boolean) => void; extra?: React.ReactNode; children: React.ReactNode }) {
  return (
    <div className="synth-effect" data-effect={id} data-on={on}>
      <div className="synth-effect-head">
        <button type="button" className="synth-switch" aria-pressed={on} onClick={() => onToggle(!on)}>{name}</button>
        {extra}
      </div>
      <div className="synth-knobs">{children}</div>
    </div>
  );
}

/** An envelope's shape, with a handle on each stage: attack, decay and release sideways, sustain up
    and down. Its knobs have the same values, for the keyboard and exact numbers. */
function Envelope({ label, params, off, onSet }: { label: string; params: EnvelopeParams; off?: boolean; onSet: Set }) {
  const drag = useRef<{ stage: Stage; pointer: number; x: number; y: number; from: number; value: number } | null>(null);
  const path = envelopePath(params);

  const move = (e: React.PointerEvent<SVGSVGElement>) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    const box = e.currentTarget.getBoundingClientRect();
    d.value = dragged(params[d.stage], d.stage, d.from, ((e.clientX - d.x) * WIDTH) / box.width, ((e.clientY - d.y) * HEIGHT) / box.height);
    onSet(params[d.stage], d.value, "update");
  };
  const finish = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    drag.current = null;
    onSet(params[d.stage], d.value, "end");
  };

  return (
    <svg className="synth-envelope" data-off={off || undefined} viewBox={`0 0 ${WIDTH} ${HEIGHT}`} preserveAspectRatio="none" role="img" aria-label={label}
      onPointerMove={move} onPointerUp={finish} onPointerCancel={finish}>
      <path className="synth-envelope-fill" d={`${path}L0 ${HEIGHT - 5}Z`} />
      <path className="synth-envelope-line" d={path} />
      {handles(params).map(({ stage, at }) => (
        <g key={stage} className="synth-handle" data-stage={stage}
          onPointerDown={(e) => {
            if (e.button !== 0) return;
            e.preventDefault();
            e.currentTarget.ownerSVGElement!.setPointerCapture(e.pointerId);
            const from = params[stage].value;
            drag.current = { stage, pointer: e.pointerId, x: e.clientX, y: e.clientY, from, value: from };
            onSet(params[stage], from, "start");
          }}>
          <title>{t({ attack: "Attack", decay: "Decay", sustain: "Sustain", release: "Release" }[stage])}</title>
          <circle className="synth-handle-area" cx={at.x} cy={at.y} r="9" />
          <circle className="synth-handle-dot" cx={at.x} cy={at.y} r="3" />
        </g>
      ))}
    </svg>
  );
}
