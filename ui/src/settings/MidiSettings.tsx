import { useCallback, useEffect, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { MidiDevices, MidiGrid, MidiRecordingMode, MidiTouch } from "../bridge/protocol";

/** Quantize on input, as the select lists it. */
const GRIDS: { value: MidiGrid; label: string }[] = [
  { value: "off", label: "Off (as played)" },
  { value: "1/4", label: "1/4 notes" },
  { value: "1/8", label: "1/8 notes" },
  { value: "1/8t", label: "1/8 triplets" },
  { value: "1/16", label: "1/16 notes" },
  { value: "1/32", label: "1/32 notes" },
];

/** Key touch, as the select lists it, each with what it does. */
const touches = (): { value: MidiTouch; label: string; note: string }[] => [
  { value: "played", label: t("As you play"), note: t("Your keyboard's notes are as loud as you play them.") },
  { value: "light", label: t("Lighter"), note: t("Less force plays louder: for a keyboard that sounds too quiet.") },
  { value: "heavy", label: t("Heavier"), note: t("It takes more force to play loud: for a keyboard that sounds too loud.") },
  { value: "fixed", label: t("Always the same"), note: t("Every note is equally loud, however hard you press.") },
];

/** Settings' MIDI tab: keyboards, their touch, the selected track playing MIDI, recording over a clip,
    quantize on input, and key to sound. Each setting is kept by the engine (Label's settings). */
export function MidiSettings({ onError }: { onError: (message: string) => void }) {
  /** MIDI: the selected instrument track plays the keyboards without being armed (Logic's way). */
  const [followSelection, setFollowSelection] = useState<boolean | null>(null);
  /** Recording over a MIDI clip: merge the new notes into it, or replace what was there. */
  const [recordingMode, setRecordingMode] = useState<MidiRecordingMode>("merge");
  const [loopTakes, setLoopTakes] = useState(true);
  const [quantise, setQuantise] = useState<MidiGrid>("off");
  const [touch, setTouch] = useState<MidiTouch>("played");
  const [fixed, setFixed] = useState("100"); // as typed

  /** Key to sound: the last measurement, or why it couldn't measure. */
  const [latency, setLatency] = useState<string | null>(null);
  const [measuring, setMeasuring] = useState(false);

  const measureLatency = async () => {
    setMeasuring(true);
    setLatency(null);
    const reply = await send({ type: "midi.measureLatency" });
    setMeasuring(false);
    setLatency(
      reply.ok
        ? t("About {total} ms on {track}: {engine} ms in Label (at most {worst}), {output} ms in the audio device.", { total: Math.round(reply.totalMs), track: reply.track, engine: Math.round(reply.engineMs), worst: Math.round(reply.worstMs), output: Math.round(reply.outputMs) })
        : reply.error,
    );
  };

  /** MIDI keyboards and controllers connected, each on or off. */
  const [keyboards, setKeyboards] = useState<MidiDevices["keyboards"] | null>(null);
  const [lookingForKeyboards, setLookingForKeyboards] = useState(false);

  const refreshKeyboards = useCallback(async (rescan = false) => {
    const reply = await send({ type: "midi.devices", rescan });
    if (reply.ok) setKeyboards(reply.keyboards);
  }, []);

  useEffect(() => {
    void refreshKeyboards();
  }, [refreshKeyboards]);

  const lookForKeyboards = async () => {
    setLookingForKeyboards(true);
    await refreshKeyboards(true);
    // The list arrives a moment after the search (daw/MidiInput.h).
    await new Promise((resolve) => setTimeout(resolve, 1500));
    await refreshKeyboards();
    setLookingForKeyboards(false);
  };

  const enableKeyboard = async (id: string, enabled: boolean) => {
    const reply = await send({ type: "midi.setDeviceEnabled", id, enabled });
    if (reply.ok) setKeyboards(reply.keyboards);
    else {
      onError(reply.error);
      await refreshKeyboards();
    }
  };

  useEffect(() => {
    void send({ type: "midi.settings" }).then((r) => {
      if (!r.ok) return;
      setFollowSelection(r.followSelection);
      setRecordingMode(r.recording);
      setLoopTakes(r.loopTakes);
      setQuantise(r.quantise);
      setTouch(r.touch);
      setFixed(String(r.fixedVelocity));
    });
  }, []);

  const changeMidi = async (change: {
    followSelection?: boolean;
    recording?: MidiRecordingMode;
    loopTakes?: boolean;
    quantise?: MidiGrid;
    touch?: MidiTouch;
    fixedVelocity?: number;
  }) => {
    if (change.followSelection !== undefined) setFollowSelection(change.followSelection);
    if (change.recording) setRecordingMode(change.recording);
    if (change.loopTakes !== undefined) setLoopTakes(change.loopTakes);
    if (change.quantise) setQuantise(change.quantise);
    if (change.touch) setTouch(change.touch);
    const reply = await send({ type: "midi.set", ...change });
    if (reply.ok) {
      setFollowSelection(reply.followSelection);
      setRecordingMode(reply.recording);
      setLoopTakes(reply.loopTakes);
      setQuantise(reply.quantise);
      setTouch(reply.touch);
      setFixed(String(reply.fixedVelocity));
    } else onError(reply.error);
  };

  if (followSelection === null) return <p className="settings-loading">{t("Reading MIDI settings…")}</p>;

  return (
    <>
      <div className="settings-row settings-keyboards">
        <span>{t("Keyboards")}</span>
        <div>
          {keyboards && keyboards.length > 0 ? (
            <ul className="settings-keyboard-list" aria-label={t("MIDI keyboards")}>
              {keyboards.map((k) => (
                <li key={k.id}>
                  <label className="settings-check-inline">
                    <input type="checkbox" checked={k.enabled} onChange={(e) => enableKeyboard(k.id, e.target.checked)} />
                    {k.name}
                  </label>
                  {k.waiting && <span className="settings-note settings-keyboard-waiting">{t("In use by another program")}</span>}
                </li>
              ))}
            </ul>
          ) : (
            <span className="settings-keyboards-none">{keyboards ? t("No MIDI keyboard connected.") : t("Looking…")}</span>
          )}
          <button
            type="button"
            className="settings-button settings-keyboards-rescan"
            disabled={lookingForKeyboards}
            onClick={lookForKeyboards}
          >
            {lookingForKeyboards ? t("Looking…") : t("Look again")}
          </button>
        </div>
      </div>
      <p className="settings-note">{t("Every keyboard that's on plays the selected (or armed) tracks. Plugged one in? Look again.")}</p>

      <div className="settings-row">
        <label htmlFor="midi-touch">{t("Key touch")}</label>
        <span className="settings-touch">
          <select id="midi-touch" value={touch} onChange={(e) => changeMidi({ touch: e.target.value as MidiTouch })}>
            {touches().map((x) => (
              <option key={x.value} value={x.value}>
                {x.label}
              </option>
            ))}
          </select>
          {touch === "fixed" && (
            <input
              type="number"
              min={1}
              max={127}
              value={fixed}
              aria-label={t("Velocity of every note, 1 to 127")}
              title={t("Velocity of every note, 1 to 127")}
              onChange={(e) => setFixed(e.target.value)}
              onBlur={() => {
                const v = Math.round(Number(fixed));
                changeMidi({ fixedVelocity: fixed.trim() && Number.isFinite(v) ? Math.min(127, Math.max(1, v)) : 100 });
              }}
              onKeyDown={(e) => e.key === "Enter" && e.currentTarget.blur()}
            />
          )}
        </span>
      </div>
      <p className="settings-note">{touches().find((x) => x.value === touch)!.note}</p>

      <label className="settings-row settings-check">
        <span>{t("Selected track")}</span>
        <span>
          <input type="checkbox" checked={followSelection} onChange={(e) => changeMidi({ followSelection: e.target.checked })} />
          {t("Plays MIDI without arming")}
        </span>
      </label>
      <p className="settings-note">
        {followSelection
          ? t("The selected instrument or vocal track plays your MIDI keyboard and musical typing (Ctrl+K), and records with R. Armed tracks play too.")
          : t("Only armed instrument and vocal tracks play your MIDI keyboard and musical typing (Ctrl+K).")}
      </p>

      <label className="settings-row">
        <span>{t("Over a clip")}</span>
        <select value={recordingMode} onChange={(e) => changeMidi({ recording: e.target.value as MidiRecordingMode })}>
          <option value="merge">{t("Merge new notes in")}</option>
          <option value="replace">{t("Replace what was there")}</option>
        </select>
      </label>
      <p className="settings-note">
        {recordingMode === "merge"
          ? t("Recording over a MIDI clip adds what you play to its notes.")
          : t("Recording over a MIDI clip clears the stretch you record and puts what you play there.")}
      </p>

      <label className="settings-row settings-check">
        <span>{t("Loop recording")}</span>
        <span>
          <input type="checkbox" checked={loopTakes} onChange={(e) => changeMidi({ loopTakes: e.target.checked })} />
          {t("Each pass is a take")}
        </span>
      </label>
      <p className="settings-note">
        {loopTakes
          ? t("Recording with looping on keeps every pass as a take of one clip; the clip's Take menu picks the one that plays. What was there before is the first take.")
          : recordingMode === "merge"
            ? t("Recording with looping on adds each pass to the last.")
            : t("Recording with looping on keeps only the last pass.")}
      </p>

      <label className="settings-row">
        <span>{t("Quantize")}</span>
        <select value={quantise} onChange={(e) => changeMidi({ quantise: e.target.value as MidiGrid })}>
          {GRIDS.map((g) => (
            <option key={g.value} value={g.value}>
              {t(g.label)}
            </option>
          ))}
        </select>
      </label>
      <p className="settings-note">
        {quantise === "off"
          ? t("Recorded and captured notes keep the timing you played.")
          : t("Recorded and captured notes start on the nearest step of this grid.")}
      </p>

      <div className="settings-row">
        <span>{t("Key to sound")}</span>
        <button type="button" className="settings-button settings-measure-latency" disabled={measuring} onClick={measureLatency}>
          {measuring ? t("Measuring…") : t("Measure")}
        </button>
      </div>
      <p className="settings-note settings-latency" role="status">
        {latency ??
          t("How long a key takes to sound through the selected track. A plugin protected in a helper adds one buffer; a smaller buffer, or Run inside Label, is faster. Bluetooth headphones are later still, often by 100 to 200 ms the computer can't see: use wired ones to play live.")}
      </p>
    </>
  );
}
