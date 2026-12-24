import { Knob } from "../components/Knob";
import type { DrumPad, Gesture } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { PadPart } from "./PadPart";
import { db, semitones } from "../effects/panels/scales";
import { decayAt, decayPosition, panning, seconds } from "./pads";
import "../effects/panels/panels.css";

/** How the chosen pad plays. A turn of a knob is one undo step; a double-click puts it back. */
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
      <div className="pad-knobs">
        <PadKnob id="level" name={t("Level")} min={-48} max={12} value={pad.gain} normal={0} format={db} onChange={(gain, g) => onChange({ gain }, g)} />
        <PadKnob id="pan" name={t("Pan")} min={-1} max={1} value={pad.pan} normal={0} format={panning} onChange={(pan, g) => onChange({ pan }, g)} />
        <PadKnob id="tune" name={t("Tune")} min={-24} max={24} step={1} value={pad.tune} normal={0} format={semitones} onChange={(tune, g) => onChange({ tune }, g)} />
        <PadKnob id="decay" name={t("Decay")} min={0} max={1} value={decayPosition(pad.decay)} normal={1} origin={0}
          format={(at) => (at >= 1 ? t("Full") : seconds(decayAt(at)))} onChange={(at, g) => onChange({ decay: decayAt(at) }, g)} />
      </div>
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

function PadKnob({ id, name, normal, ...knob }: { id: string; name: string; normal: number } & Omit<React.ComponentProps<typeof Knob>, "label" | "reset" | "input">) {
  return (
    <div className="own-knob" data-setting={id}>
      <span aria-hidden="true">{name}</span>
      <Knob label={name} reset={normal} {...knob} />
    </div>
  );
}
