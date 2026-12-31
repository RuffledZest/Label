import { useEffect, useRef, useState } from "react";
import { on, send } from "../bridge/client";
import type { AudioDeviceInfo } from "../bridge/protocol";
import { Range } from "../components/Range";
import { t } from "../i18n/i18n";
import { addClick, clampDelay, firstGuess, isLit, LONGEST_MS, middle, shownDelay } from "./soundDelay";

type Props = { audio: AudioDeviceInfo; left: number; onError: (message: string) => void; onClose: (refocus: boolean) => void };

/** The sound output's delay, and Calibrate: a click plays through the output, and the user moves a flash
    until both come together. Closes on Escape or a press elsewhere. */
export function DelayPanel({ audio, left, onError, onClose }: Props) {
  const ref = useRef<HTMLDivElement>(null);
  const [calibrating, setCalibrating] = useState(false);
  const measured = audio.measuredDelayMs !== null;

  const close = useRef(onClose);
  close.current = onClose;
  useEffect(() => {
    ref.current?.focus();
    const press = (e: PointerEvent) => {
      const at = e.target as HTMLElement;
      // The button that opened it closes it by itself.
      if (!ref.current?.contains(at) && !at.closest?.(".status-delay")) close.current(false);
    };
    window.addEventListener("pointerdown", press, true);
    return () => window.removeEventListener("pointerdown", press, true);
  }, []);

  const keep = async (ms: number | null) => {
    const reply = await send({ type: "audio.setDelay", ms });
    if (!reply.ok) onError(reply.error);
    setCalibrating(false);
    ref.current?.focus();
  };

  return (
    <div
      ref={ref}
      className="load-panel delay-panel"
      role="dialog"
      aria-label={t("Sound delay")}
      tabIndex={-1}
      style={{ left: `min(${left}px, calc(100vw - 22rem))` }}
      onKeyDown={(e) => {
        if (e.key !== "Escape") return;
        e.stopPropagation();
        onClose(true);
      }}
    >
      <div className="delay-panel-head">
        <span>{t("Sound delay")}</span>
        <strong>{shownDelay(audio)}</strong>
      </div>
      {calibrating ? (
        <Calibrate first={firstGuess(audio)} onKeep={(ms) => void keep(ms)} onCancel={() => setCalibrating(false)} onError={onError} />
      ) : (
        <>
          <p className="load-panel-note">
            {measured
              ? t("Measured for {device}. The playhead waits for the sound, so what you see is what you hear.", { device: audio.device })
              : audio.bluetooth
                ? t("{device} is a Bluetooth output. The real delay is longer than the system says, so the playhead runs ahead of what you hear.", { device: audio.device })
                : t("What the driver of {device} reports. If the playhead runs ahead of what you hear, calibrate it.", { device: audio.device })}
          </p>
          <p className="load-panel-note">
            {t("Notes you play live still sound this late: nothing can take that away. To play or record, use speakers or wired headphones.")}
          </p>
          <div className="load-panel-foot">
            <button type="button" className="text-button" onClick={() => setCalibrating(true)}>
              {measured ? t("Calibrate Again") : t("Calibrate")}
            </button>
            {measured && (
              <button type="button" className="text-button" onClick={() => void keep(null)}>
                {t("Forget")}
              </button>
            )}
          </div>
        </>
      )}
    </div>
  );
}

type CalibrateProps = { first: number; onKeep: (ms: number) => void; onCancel: () => void; onError: (message: string) => void };

function Calibrate({ first, onKeep, onCancel, onError }: CalibrateProps) {
  const [ms, setMs] = useState(first);
  const now = useRef(ms);
  now.current = ms;
  const flash = useRef<HTMLDivElement>(null);
  const slider = useRef<HTMLDivElement>(null);
  const [heardFrom, setHeardFrom] = useState(false); // the first click has left

  const failed = useRef({ onError, onCancel });
  failed.current = { onError, onCancel };
  useEffect(() => {
    let starts: number[] = [];
    let period = 0;
    let frame = 0;
    const draw = () => {
      if (flash.current) flash.current.dataset.lit = String(isLit(middle(starts), period, now.current, performance.now()));
      frame = requestAnimationFrame(draw);
    };
    const off = on("audio.delayClicked", (click) => {
      period = click.periodMs;
      starts = addClick(starts, click, performance.now());
      setHeardFrom(true);
      if (!frame) frame = requestAnimationFrame(draw);
    });
    // The song would cover the click.
    void send({ type: "transport.stop" });
    void send({ type: "audio.delayClick", on: true }).then((reply) => {
      if (reply.ok) return;
      failed.current.onError(reply.error);
      failed.current.onCancel();
    });
    slider.current?.querySelector("input")?.focus();
    return () => {
      off();
      cancelAnimationFrame(frame);
      void send({ type: "audio.delayClick", on: false });
    };
  }, []);

  const nudge = (by: number) => setMs((v) => clampDelay(v + by));

  return (
    <>
      <div ref={flash} className="delay-flash" data-lit="false" aria-hidden="true">
        {!heardFrom && t("Starting the click…")}
      </div>
      <p className="load-panel-note">{t("Move the slider until the flash and the click come together. Flash first: move right. Click first: move left.")}</p>
      <div className="delay-slider" ref={slider}>
        <button type="button" className="text-button" aria-label={t("5 ms less")} onClick={() => nudge(-5)}>−</button>
        <Range min={0} max={LONGEST_MS} step={5} value={ms} aria-label={t("Sound delay")} aria-valuetext={`${ms} ms`} onChange={(e) => setMs(clampDelay(Number(e.currentTarget.value)))} />
        <button type="button" className="text-button" aria-label={t("5 ms more")} onClick={() => nudge(5)}>+</button>
        <output>{ms} ms</output>
      </div>
      <div className="load-panel-foot">
        <button type="button" className="text-button" onClick={onCancel}>{t("Cancel")}</button>
        <button type="button" className="text-button" data-primary="true" onClick={() => onKeep(ms)}>{t("Use This Delay")}</button>
      </div>
    </>
  );
}
