import { useCallback, useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import type { AudioOptions, Command } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import "./settings.css";

const SYSTEM = "__system__";

/** Friendly names for the Windows drivers; anything else shows its own name. */
const DRIVERS: Record<string, { label: string; note: string }> = {
  "Windows Audio": {
    label: "Windows Audio (shared)",
    note: "Plays alongside other apps. The safe default.",
  },
  "Windows Audio (Low Latency Mode)": {
    label: "Windows Audio (shared, low latency)",
    note: "Plays alongside other apps with smaller buffers, where the device supports it.",
  },
  "Windows Audio (Exclusive Mode)": {
    label: "Windows Audio (exclusive)",
    note: "Low latency without an ASIO driver. Other apps go silent while Label uses the device.",
  },
  ASIO: {
    label: "ASIO (audio interfaces)",
    note: "Your interface's own driver: the lowest latency, and all of its inputs and outputs. Other apps may go silent while Label uses it.",
  },
};

const kHz = (rate: number) => `${(rate / 1000).toLocaleString(undefined, { maximumFractionDigits: 1 })} kHz`;

export function AudioSettings({ onClose }: { onClose: () => void }) {
  const [options, setOptions] = useState<AudioOptions | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const refresh = useCallback(async () => {
    const reply = await send({ type: "audio.options" });
    if (reply.ok) setOptions(reply.options);
  }, []);

  useEffect(() => {
    refresh();
    // Windows can change the device under us (unplugged headphones, new default).
    return on("audio.device", () => void refresh());
  }, [refresh]);

  const apply = async (change: Omit<Extract<Command, { type: "audio.set" }>, "type">) => {
    setBusy(true);
    setError(null);
    const reply = await send({ type: "audio.set", ...change });
    if (!reply.ok) setError(reply.error);
    await refresh();
    setBusy(false);
  };

  const current = options?.current;
  const latencyFor = (size: number) => (current?.sampleRate ? (1000 * size) / current.sampleRate : 0);
  const driverNote = options ? DRIVERS[options.driver]?.note : undefined;
  // ASIO: one interface is input and output, and there's no Windows default to follow.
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
              {!asio && <option value={SYSTEM}>Windows default ({options.systemDefault || "none"})</option>}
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
                ? "Follows whatever Windows uses, and switches with it."
                : "Stays on this device even if Windows switches."}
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
                  {name === options.systemDefaultInput && !asio ? " (Windows default)" : ""}
                </option>
              ))}
            </select>
          </label>
          <p className="settings-note">
            {asio
              ? "All of the interface's inputs open with it; each audio track picks one (or a stereo pair) under its name."
              : "What tracks record from. Arming a track picks the Windows default microphone if none is chosen."}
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
