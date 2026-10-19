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
    note: "Lowest latency until ASIO arrives. Other apps go silent while Label uses the device.",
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
            <span>Output</span>
            <select
              value={current?.followsSystem ? SYSTEM : current?.device ?? SYSTEM}
              disabled={busy}
              onChange={(e) =>
                apply(e.target.value === SYSTEM ? { followSystem: true } : { followSystem: false, device: e.target.value })
              }
            >
              <option value={SYSTEM}>Windows default ({options.systemDefault || "none"})</option>
              {options.outputs.map((name) => (
                <option key={name} value={name}>
                  {name}
                </option>
              ))}
            </select>
          </label>
          <p className="settings-note">
            {current?.followsSystem
              ? "Follows whatever Windows uses, and switches with it."
              : "Stays on this device even if Windows switches."}
          </p>

          <label className="settings-row">
            <span>Input</span>
            <select value={current?.input ?? ""} disabled={busy || !current} onChange={(e) => apply({ input: e.target.value })}>
              <option value="">None</option>
              {options.inputs.map((name) => (
                <option key={name} value={name}>
                  {name}
                  {name === options.systemDefaultInput ? " (Windows default)" : ""}
                </option>
              ))}
            </select>
          </label>
          <p className="settings-note">
            What tracks record from. Arming a track picks the Windows default microphone if none is chosen.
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
