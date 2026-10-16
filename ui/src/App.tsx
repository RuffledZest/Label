import { useEffect, useState } from "react";
import product from "../../product.json";
import { isConnected, on, send } from "./bridge/client";
import type { Replies } from "./bridge/protocol";
import { LevelMeter } from "./components/LevelMeter";

type AppInfo = Replies["app.info"];

function formatDevice(audio: AppInfo["audio"]) {
  if (!audio) return "No audio device";
  const rate = `${(audio.sampleRate / 1000).toLocaleString(undefined, { maximumFractionDigits: 1 })} kHz`;
  const device = audio.followsSystem ? `${audio.device} (Windows default)` : audio.device;
  return `${audio.driver} · ${device} · ${rate} · ${audio.bufferSize} samples · ${audio.outputLatencyMs.toFixed(1)} ms`;
}

export function App() {
  const connected = isConnected();
  const [info, setInfo] = useState<AppInfo | null>(null);
  const [playing, setPlaying] = useState(false);
  const [error, setError] = useState<string | null>(null);

  useEffect(() => {
    if (!connected) return;
    // The app keeps the WebView hidden until this, so the first thing you see is a finished UI.
    // (Not rAF: a hidden WebView doesn't run animation frames.)
    void send({ type: "ui.ready" });
    send({ type: "app.info" }).then((reply) => {
      if (reply.ok) setInfo(reply);
      else setError(reply.error);
    });
    return on("audio.device", (audio) => setInfo((prev) => (prev ? { ...prev, audio } : prev)));
  }, [connected]);

  async function toggleTone() {
    const next = !playing;
    setPlaying(next); // optimistic: the button answers instantly, the engine confirms
    const reply = await send({ type: "tone.set", on: next });
    if (reply.ok) {
      setPlaying(reply.on);
      setError(null);
    } else {
      setPlaying(!next);
      setError(reply.error);
    }
  }

  return (
    <div className="shell">
      <header className="titlebar">
        <span className="wordmark">{product.name}</span>
        <span className="version">{info?.version ?? product.version}</span>
        <span className="status" data-connected={connected}>
          <span className="status-dot" aria-hidden="true" />
          {connected ? "Engine connected" : "Browser preview: engine not connected"}
        </span>
      </header>

      <main className="stage">
        <section className="panel" aria-labelledby="tone-title">
          <div className="panel-head">
            <div>
              <h1 id="tone-title">Audio check</h1>
              <p className="subtle">440 Hz sine at −12 dBFS, straight to your output device.</p>
            </div>
            <button
              type="button"
              className="tone-button"
              aria-pressed={playing}
              disabled={!connected}
              onClick={toggleTone}
            >
              <span className="tone-icon" aria-hidden="true" data-playing={playing} />
              {playing ? "Stop tone" : "Play tone"}
            </button>
          </div>

          <LevelMeter />

          <dl className="device">
            <dt>Output</dt>
            <dd>{connected ? (info ? formatDevice(info.audio) : "Asking the engine…") : "Open in the app to use audio"}</dd>
          </dl>

          {error && (
            <p className="error" role="alert">
              {error}
            </p>
          )}
        </section>
      </main>
    </div>
  );
}
