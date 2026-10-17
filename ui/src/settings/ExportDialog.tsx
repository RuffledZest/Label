import { useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import "./settings.css";

type Phase = { kind: "settings" } | { kind: "running"; progress: number } | { kind: "done"; path: string } | { kind: "error"; message: string };

const RATES = [44100, 48000, 88200, 96000];
const kHz = (rate: number) => `${(rate / 1000).toLocaleString(undefined, { maximumFractionDigits: 1 })} kHz`;

/** File → Export: render the song to a WAV or FLAC file in the background. */
export function ExportDialog({ onClose, deviceRate }: { onClose: () => void; deviceRate: number | null }) {
  const [format, setFormat] = useState<"wav" | "flac">("wav");
  const [bitDepth, setBitDepth] = useState(24);
  const [sampleRate, setSampleRate] = useState(deviceRate && RATES.includes(deviceRate) ? deviceRate : 48000);
  const [phase, setPhase] = useState<Phase>({ kind: "settings" });

  useEffect(() => on("export.progress", ({ progress }) => setPhase((p) => (p.kind === "running" ? { kind: "running", progress } : p))), []);

  // FLAC has no 32-bit float.
  useEffect(() => {
    if (format === "flac" && bitDepth === 32) setBitDepth(24);
  }, [format, bitDepth]);

  const start = async () => {
    setPhase({ kind: "running", progress: 0 });
    const reply = await send({ type: "project.export", format, bitDepth, sampleRate });
    if (!reply.ok) setPhase({ kind: "error", message: reply.error });
    else if (reply.cancelled || !reply.path) setPhase({ kind: "settings" });
    else setPhase({ kind: "done", path: reply.path });
  };

  if (phase.kind === "running") {
    return (
      <Dialog title="Exporting…" actions={[{ label: "Cancel", onClick: () => send({ type: "project.cancelExport" }) }]}>
        <div className="export-progress" role="progressbar" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(phase.progress * 100)}>
          <div className="export-progress-fill" style={{ transform: `scaleX(${phase.progress})` }} />
        </div>
        <p className="settings-note export-note">{Math.round(phase.progress * 100)}%. You can keep working while it renders.</p>
      </Dialog>
    );
  }

  if (phase.kind === "done") {
    const name = phase.path.split(/[\\/]/).pop();
    return (
      <Dialog
        title="Export finished"
        onCancel={onClose}
        actions={[
          { label: "Show in Folder", onClick: () => send({ type: "app.reveal", path: phase.path }) },
          { label: "Done", kind: "primary", onClick: onClose },
        ]}
      >
        <p>
          Saved <strong>{name}</strong>.
        </p>
      </Dialog>
    );
  }

  return (
    <Dialog
      title="Export Song"
      onCancel={onClose}
      actions={[
        { label: "Cancel", onClick: onClose },
        { label: "Export…", kind: "primary", onClick: start },
      ]}
    >
      <div className="settings-form">
        <label className="settings-row">
          <span>Format</span>
          <select value={format} onChange={(e) => setFormat(e.target.value as "wav" | "flac")}>
            <option value="wav">WAV (uncompressed)</option>
            <option value="flac">FLAC (lossless, smaller)</option>
          </select>
        </label>
        <label className="settings-row">
          <span>Bit depth</span>
          <select value={bitDepth} onChange={(e) => setBitDepth(Number(e.target.value))}>
            <option value={16}>16-bit (CD)</option>
            <option value={24}>24-bit</option>
            {format === "wav" && <option value={32}>32-bit float</option>}
          </select>
        </label>
        <label className="settings-row">
          <span>Sample rate</span>
          <select value={sampleRate} onChange={(e) => setSampleRate(Number(e.target.value))}>
            {RATES.map((r) => (
              <option key={r} value={r}>
                {kHz(r)}
              </option>
            ))}
          </select>
        </label>
        <p className="settings-note">The whole song, plus 3 seconds so reverbs and note releases finish.</p>
        {phase.kind === "error" && (
          <p className="settings-error" role="alert">
            {phase.message}
          </p>
        )}
      </div>
    </Dialog>
  );
}
