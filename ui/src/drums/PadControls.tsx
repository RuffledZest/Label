import { Range } from "../components/Range";
import type { DrumPad, Gesture } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { PadPart } from "./PadPart";
import { decayAt, decayPosition, decibels, panning, seconds, semitones } from "./pads";

/** How the chosen pad plays. A drag of a slider is one undo step; a double-click puts it back. */
export function PadControls({ pad, loading, onChange, onLoad, onReset }: {
  pad: DrumPad;
  loading: boolean;
  onChange: (values: Partial<DrumPad>, gesture?: Gesture) => void;
  onLoad: () => void;
  onReset: () => void;
}) {
  const rename = (input: HTMLInputElement) => {
    const name = input.value.trim();
    if (name && name !== pad.name) onChange({ name });
    else input.value = pad.name;
  };

  return (
    <div className="pad-controls" role="group" aria-label={t("Settings of {name}", { name: pad.name })}>
      <div className="pad-head">
        <input key={pad.name} className="pad-name" defaultValue={pad.name} maxLength={60} aria-label={t("Pad name")} title={t("Pad name")}
          onBlur={(e) => rename(e.currentTarget)}
          onKeyDown={(e) => {
            if (e.key !== "Enter" && e.key !== "Escape") return;
            // Only the field: Escape would also close the dialog this may be in.
            e.preventDefault();
            e.stopPropagation();
            if (e.key === "Escape") e.currentTarget.value = pad.name;
            e.currentTarget.blur();
          }} />
        <button type="button" disabled={loading} onClick={onLoad} title={t("Choose an audio file for this pad; more than one fill the pads after it. They are copied into the song.")}>
          {loading ? t("Loading…") : t("Load Sound…")}
        </button>
        <button type="button" onClick={onReset} title={t("Back to the kit's own sound and settings")}>{t("Reset")}</button>
      </div>
      {pad.own && !pad.missing && pad.length > 0 && <PadPart pad={pad} onChange={onChange} />}
      <Slider name={t("Level")} min={-48} max={12} step={0.1} value={pad.gain} normal={0} text={decibels(pad.gain)} onChange={(gain, g) => onChange({ gain }, g)} />
      <Slider name={t("Pan")} min={-1} max={1} step={0.01} value={pad.pan} normal={0} text={panning(pad.pan)} onChange={(pan, g) => onChange({ pan }, g)} />
      <Slider name={t("Tune")} min={-24} max={24} step={1} value={pad.tune} normal={0} text={semitones(pad.tune)} onChange={(tune, g) => onChange({ tune }, g)} />
      <Slider name={t("Decay")} min={0} max={1} step={0.001} value={decayPosition(pad.decay)} normal={1} text={pad.decay > 0 ? seconds(pad.decay) : t("Full")}
        onChange={(at, g) => onChange({ decay: decayAt(at) }, g)} />
      <label className="pad-row" title={t("Pads in the same group stop each other, as a closed hi-hat stops the open one")}>
        <span>{t("Stops with")}</span>
        <select value={pad.choke} onChange={(e) => onChange({ choke: Number(e.target.value) })}>
          <option value={0}>{t("Nothing")}</option>
          {[1, 2, 3, 4, 5, 6, 7, 8].map((n) => <option key={n} value={n}>{t("Group {number}", { number: n })}</option>)}
        </select>
      </label>
      <label className="pad-held" title={t("Off: the sound rings to its end however short the note is")}>
        <input type="checkbox" checked={pad.held} onChange={(e) => onChange({ held: e.target.checked })} />
        <span>{t("Stop when the note ends")}</span>
      </label>
    </div>
  );
}

function Slider({ name, min, max, step, value, normal, text, onChange }: {
  name: string;
  min: number;
  max: number;
  step: number;
  value: number;
  /** Where a double-click puts it. */
  normal: number;
  text: string;
  onChange: (value: number, gesture?: Gesture) => void;
}) {
  return (
    <label className="pad-row">
      <span>{name}</span>
      <Range min={min} max={max} step={step} value={value} origin={min < 0 && max > 0 ? 0 : min} aria-valuetext={text}
        onPointerDown={() => onChange(value, "start")}
        onChange={(e) => onChange(Number(e.target.value), "update")}
        onPointerUp={(e) => onChange(Number(e.currentTarget.value), "end")}
        onDoubleClick={() => onChange(normal)} />
      <span className="pad-value">{text}</span>
    </label>
  );
}
