import { useCallback, useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import type { AudioOptions, Command, MidiDevices, MidiGrid, MidiRecordingMode } from "../bridge/protocol";

/** Quantize on input, as the select lists it. */
const GRIDS: { value: MidiGrid; label: string }[] = [
  { value: "off", label: "Off (as played)" },
  { value: "1/4", label: "1/4 notes" },
  { value: "1/8", label: "1/8 notes" },
  { value: "1/8t", label: "1/8 triplets" },
  { value: "1/16", label: "1/16 notes" },
  { value: "1/32", label: "1/32 notes" },
];
import { Dialog } from "../components/Dialog";
import { DRIVERS, system } from "./system";
import "./settings.css";

const SYSTEM = "__system__";

const kHz = (rate: number) => `${(rate / 1000).toLocaleString(undefined, { maximumFractionDigits: 1 })} kHz`;

export function AudioSettings({ onClose }: { onClose: () => void }) {
  const [options, setOptions] = useState<AudioOptions | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [note, setNote] = useState<string | null>(null);
  /** MIDI: the selected instrument track plays the keyboards without being armed (Logic's way). */
  const [followSelection, setFollowSelection] = useState<boolean | null>(null);
  /** Recording over a MIDI clip: merge the new notes into it, or replace what was there. */
  const [recordingMode, setRecordingMode] = useState<MidiRecordingMode>("merge");
  const [quantise, setQuantise] = useState<MidiGrid>("off");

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
        ? `About ${Math.round(reply.totalMs)} ms on ${reply.track}: ${Math.round(reply.engineMs)} ms in Label (at most ${Math.round(reply.worstMs)}), ${Math.round(reply.outputMs)} ms in the audio device.`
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
      setError(reply.error);
      await refreshKeyboards();
    }
  };

  useEffect(() => {
    void send({ type: "midi.settings" }).then((r) => {
      if (!r.ok) return;
      setFollowSelection(r.followSelection);
      setRecordingMode(r.recording);
      setQuantise(r.quantise);
    });
  }, []);

  const changeMidi = async (change: { followSelection?: boolean; recording?: MidiRecordingMode; quantise?: MidiGrid }) => {
    if (change.followSelection !== undefined) setFollowSelection(change.followSelection);
    if (change.recording) setRecordingMode(change.recording);
    if (change.quantise) setQuantise(change.quantise);
    const reply = await send({ type: "midi.set", ...change });
    if (reply.ok) {
      setFollowSelection(reply.followSelection);
      setRecordingMode(reply.recording);
      setQuantise(reply.quantise);
    } else setError(reply.error);
  };

  const refresh = useCallback(async () => {
    const reply = await send({ type: "audio.options" });
    if (reply.ok) setOptions(reply.options);
  }, []);

  useEffect(() => {
    refresh();
    // The system can change the device under us (unplugged headphones, new default).
    return on("audio.device", () => void refresh());
  }, [refresh]);

  const apply = async (change: Omit<Extract<Command, { type: "audio.set" }>, "type">) => {
    setBusy(true);
    setError(null);
    setNote(null);
    const reply = await send({ type: "audio.set", ...change });
    if (!reply.ok) setError(reply.error);
    else setNote(reply.note ?? null);
    await refresh();
    setBusy(false);
  };

  const current = options?.current;
  const latencyFor = (size: number) => (current?.sampleRate ? (1000 * size) / current.sampleRate : 0);
  const driverNote = options ? DRIVERS[options.driver]?.note : undefined;
  // ASIO: one interface is input and output, and there's no system default to follow.
  const asio = options?.driver === "ASIO";

  return (
    <Dialog title="Audio Settings" onCancel={onClose} actions={[{ label: "Done", kind: "primary", onClick: onClose }]}>
      {!options ? (
        <p className="settings-loading">Reading audio devices…</p>
      ) : (
        <div className="settings-form" aria-busy={busy}>
          <label className="settings-row">
            <span>Driver</span>
            <select value={options.driver} disabled={busy} onChange={(e) => apply({ driver: e.target.value })}>
              {options.drivers.map((d) => (
                <option key={d} value={d}>
                  {DRIVERS[d]?.label ?? d}
                </option>
              ))}
            </select>
          </label>
          {driverNote && <p className="settings-note">{driverNote}</p>}

          <label className="settings-row">
            <span>{asio ? "Interface" : "Output"}</span>
            <select
              value={current?.followsSystem && !asio ? SYSTEM : current?.device ?? SYSTEM}
              disabled={busy}
              onChange={(e) =>
                apply(e.target.value === SYSTEM ? { followSystem: true } : { followSystem: false, device: e.target.value })
              }
            >
              {!asio && <option value={SYSTEM}>{system.defaultDevice} ({options.systemDefault || "none"})</option>}
              {options.outputs.map((name) => (
                <option key={name} value={name}>
                  {name}
                </option>
              ))}
            </select>
          </label>
          <p className="settings-note">
            {asio
              ? "The interface Label plays and records through."
              : current?.followsSystem
                ? `Follows whatever ${system.owner} uses, and switches with it.`
                : `Stays on this device even if ${system.owner} switches.`}
          </p>

          {current && current.outputPairs.length > 1 && (
            <>
              <label className="settings-row">
                <span>Main outputs</span>
                <select value={current.outputPair} disabled={busy} onChange={(e) => apply({ outputPair: Number(e.target.value) })}>
                  {current.outputPairs.map((name, i) => (
                    <option key={name} value={i}>
                      {name}
                    </option>
                  ))}
                </select>
              </label>
              <p className="settings-note">The outputs the song plays through (your speakers or headphones).</p>
            </>
          )}

          <label className="settings-row">
            <span>Input</span>
            <select value={current?.input ?? ""} disabled={busy || !current} onChange={(e) => apply({ input: e.target.value })}>
              <option value="">None</option>
              {options.inputs.map((name) => (
                <option key={name} value={name}>
                  {name}
                  {name === options.systemDefaultInput && !asio ? ` (${system.defaultDevice})` : ""}
                </option>
              ))}
            </select>
          </label>
          <p className="settings-note">
            {asio
              ? "All of the interface's inputs open with it; each audio track picks one (or a stereo pair) under its name."
              : `What tracks record from. Arming a track picks ${system.defaultMicrophone} if none is chosen.`}
          </p>

          <label className="settings-row">
            <span>Sample rate</span>
            <select value={current?.sampleRate ?? ""} disabled={busy || !current} onChange={(e) => apply({ sampleRate: Number(e.target.value) })}>
              {options.sampleRates.map((rate) => (
                <option key={rate} value={rate}>
                  {kHz(rate)}
                </option>
              ))}
            </select>
          </label>

          <label className="settings-row">
            <span>Buffer size</span>
            <select value={current?.bufferSize ?? ""} disabled={busy || !current} onChange={(e) => apply({ bufferSize: Number(e.target.value) })}>
              {options.bufferSizes.map((size) => (
                <option key={size} value={size}>
                  {size} samples · {latencyFor(size).toFixed(1)} ms
                </option>
              ))}
            </select>
          </label>
          <p className="settings-note">Smaller buffers respond faster but need more CPU; raise it if you hear crackles.</p>

          {followSelection !== null && (
            <>
              <label className="settings-row settings-check">
                <span>MIDI</span>
                <span>
                  <input type="checkbox" checked={followSelection} onChange={(e) => changeMidi({ followSelection: e.target.checked })} />
                  Selected track plays MIDI
                </span>
              </label>
              <p className="settings-note">
                {followSelection
                  ? "The selected instrument track plays your MIDI keyboard and musical typing (Ctrl+K), and records with R, without arming it. Armed tracks play too."
                  : "Only armed instrument tracks play your MIDI keyboard and musical typing (Ctrl+K)."}
              </p>

              <div className="settings-row settings-keyboards">
                <span>Keyboards</span>
                <div>
                  {keyboards && keyboards.length > 0 ? (
                    <ul className="settings-keyboard-list" aria-label="MIDI keyboards">
                      {keyboards.map((k) => (
                        <li key={k.id}>
                          <label className="settings-check-inline">
                            <input type="checkbox" checked={k.enabled} onChange={(e) => enableKeyboard(k.id, e.target.checked)} />
                            {k.name}
                          </label>
                        </li>
                      ))}
                    </ul>
                  ) : (
                    <span className="settings-keyboards-none">{keyboards ? "No MIDI keyboard connected." : "Looking…"}</span>
                  )}
                  <button type="button" className="settings-button settings-keyboards-rescan" disabled={lookingForKeyboards} onClick={lookForKeyboards}>
                    {lookingForKeyboards ? "Looking…" : "Look again"}
                  </button>
                </div>
              </div>
              <p className="settings-note">Every keyboard that's on plays the selected (or armed) instrument tracks. Plugged one in? Look again.</p>

              <label className="settings-row">
                <span>Over a clip</span>
                <select value={recordingMode} onChange={(e) => changeMidi({ recording: e.target.value as MidiRecordingMode })}>
                  <option value="merge">Merge new notes in</option>
                  <option value="replace">Replace what was there</option>
                </select>
              </label>
              <p className="settings-note">
                {recordingMode === "merge"
                  ? "Recording over a MIDI clip adds what you play to its notes; on a loop, each pass adds to the last."
                  : "Recording over a MIDI clip clears the stretch you record and puts what you play there."}
              </p>

              <div className="settings-row">
                <span>Key to sound</span>
                <button type="button" className="settings-button settings-measure-latency" disabled={measuring} onClick={measureLatency}>
                  {measuring ? "Measuring…" : "Measure"}
                </button>
              </div>
              <p className="settings-note settings-latency" role="status">
                {latency ??
                  "How long a key takes to sound through the selected track. Plugins protected in a helper add one buffer; a smaller buffer or Run inside Label is faster."}
              </p>

              <label className="settings-row">
                <span>Quantize</span>
                <select value={quantise} onChange={(e) => changeMidi({ quantise: e.target.value as MidiGrid })}>
                  {GRIDS.map((g) => (
                    <option key={g.value} value={g.value}>
                      {g.label}
                    </option>
                  ))}
                </select>
              </label>
              <p className="settings-note">
                {quantise === "off"
                  ? "Recorded and captured notes keep the timing you played."
                  : "Recorded and captured notes start on the nearest step of this grid."}
              </p>
            </>
          )}
          {note && (
            <p className="settings-note" role="status">
              {note}
            </p>
          )}

          {current?.hasControlPanel && (
            <div className="settings-row">
              <span />
              <button
                type="button"
                className="settings-button"
                disabled={busy}
                onClick={async () => {
                  const reply = await send({ type: "audio.showPanel" });
                  if (!reply.ok) setError(reply.error);
                  await refresh();
                }}
              >
                {current.device} settings…
              </button>
            </div>
          )}

          <div className="settings-status" role="status">
            {current
              ? `Playing through ${current.device} at ${kHz(current.sampleRate)}, ${current.outputLatencyMs.toFixed(1)} ms output latency.`
              : "No audio output is open."}
          </div>

          {error && (
            <p className="settings-error" role="alert">
              {error}
            </p>
          )}
        </div>
      )}
    </Dialog>
  );
}
