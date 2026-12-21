import { useCallback, useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import type { AudioOptions, Command } from "../bridge/protocol";

import { Dialog } from "../components/Dialog";
import { EditingSettings } from "./EditingSettings";
import { MidiSettings } from "./MidiSettings";
import { ShortcutEditor } from "../keys/ShortcutEditor";
import type { KeyOverrides } from "../keys/keymap";
import { LanguageSettings } from "./LanguageSettings";
import { t as text } from "../i18n/i18n";
import { DRIVERS, system } from "./system";
import "./settings.css";

const SYSTEM = "__system__";

const kHz = (rate: number) => `${(rate / 1000).toLocaleString(undefined, { maximumFractionDigits: 1 })} kHz`;

export type Tab = "audio" | "midi" | "editing" | "shortcuts" | "language";
const TABS: { id: Tab; label: string }[] = [
  { id: "audio", label: "Audio" },
  { id: "midi", label: "MIDI" },
  { id: "editing", label: "Editing" },
  { id: "shortcuts", label: "Shortcuts" },
  { id: "language", label: "Language" },
];

type Props = {
  onClose: () => void;
  initialTab?: Tab;
  /** The keyboard shortcuts the user changed, and how to change them (Shortcuts tab). */
  keys: KeyOverrides;
  onKeysChange: (next: KeyOverrides) => void;
};

export function AudioSettings({ onClose, initialTab = "audio", keys, onKeysChange }: Props) {
  const [options, setOptions] = useState<AudioOptions | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [note, setNote] = useState<string | null>(null);
  /** Audio (devices, buffer), MIDI (keyboards, recording, quantize, key to sound) or Editing (fades, normalize). */
  const [tab, setTab] = useState<Tab>(initialTab);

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
          <div
            className="settings-tabs"
            role="tablist"
            aria-label="Settings"
            onKeyDown={(e) => {
              if (e.key === "ArrowLeft" || e.key === "ArrowRight") {
                e.preventDefault();
                const step = e.key === "ArrowRight" ? 1 : TABS.length - 1;
                setTab((t) => TABS[(TABS.findIndex((x) => x.id === t) + step) % TABS.length].id);
              }
            }}
          >
            {TABS.map(({ id: t, label }) => (
              <button
                key={t}
                type="button"
                role="tab"
                id={`settings-tab-${t}`}
                aria-selected={tab === t}
                aria-controls={`settings-panel-${t}`}
                tabIndex={tab === t ? 0 : -1}
                onClick={() => setTab(t)}
              >
                {text(label)}
              </button>
            ))}
          </div>

          {tab === "shortcuts" ? (
            <div className="settings-panel" role="tabpanel" id="settings-panel-shortcuts" aria-labelledby="settings-tab-shortcuts">
              <ShortcutEditor overrides={keys} onChange={onKeysChange} />
            </div>
          ) : tab === "language" ? (
            <div className="settings-panel" role="tabpanel" id="settings-panel-language" aria-labelledby="settings-tab-language">
              <LanguageSettings onError={setError} />
            </div>
          ) : tab === "editing" ? (
            <div className="settings-panel" role="tabpanel" id="settings-panel-editing" aria-labelledby="settings-tab-editing">
              <EditingSettings onError={setError} />
            </div>
          ) : tab === "midi" ? (
            <div className="settings-panel" role="tabpanel" id="settings-panel-midi" aria-labelledby="settings-tab-midi">
              <MidiSettings onError={setError} />
            </div>
          ) : (
            <div className="settings-panel" role="tabpanel" id="settings-panel-audio" aria-labelledby="settings-tab-audio">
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
                  value={current?.followsSystem && !asio ? SYSTEM : (current?.device ?? SYSTEM)}
                  disabled={busy}
                  onChange={(e) =>
                    apply(e.target.value === SYSTEM ? { followSystem: true } : { followSystem: false, device: e.target.value })
                  }
                >
                  {!asio && (
                    <option value={SYSTEM}>
                      {system.defaultDevice} ({options.systemDefault || "none"})
                    </option>
                  )}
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
                <select
                  value={current?.sampleRate ?? ""}
                  disabled={busy || !current}
                  onChange={(e) => apply({ sampleRate: Number(e.target.value) })}
                >
                  {options.sampleRates.map((rate) => (
                    <option key={rate} value={rate}>
                      {kHz(rate)}
                    </option>
                  ))}
                </select>
              </label>

              <label className="settings-row">
                <span>Buffer size</span>
                <select
                  value={current?.bufferSize ?? ""}
                  disabled={busy || !current}
                  onChange={(e) => apply({ bufferSize: Number(e.target.value) })}
                >
                  {options.bufferSizes.map((size) => (
                    <option key={size} value={size}>
                      {size} samples · {latencyFor(size).toFixed(1)} ms
                    </option>
                  ))}
                </select>
              </label>
              <p className="settings-note">Smaller buffers respond faster but need more CPU; raise it if you hear crackles.</p>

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
            </div>
          )}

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
