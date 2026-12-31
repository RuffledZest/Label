import { useEffect, useRef, useState } from "react";
import type { AudioDeviceInfo } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { DelayPanel } from "./DelayPanel";
import { shownDelay } from "./soundDelay";
import { transport } from "../state/transport";
import "./engineLoad.css";
import "./delayPanel.css";

/** The status bar's sound delay: how long the sound takes from Label to the ear on this output. Clicking it
    opens the panel that measures it (DelayPanel). A measured delay holds the playhead back to match. */
export function DelayMeter({ audio, onError }: { audio: AudioDeviceInfo; onError: (message: string) => void }) {
  const button = useRef<HTMLButtonElement>(null);
  const [left, setLeft] = useState<number | null>(null); // open: where
  const unsure = audio.bluetooth && audio.measuredDelayMs === null;

  useEffect(() => {
    transport.setDelay(audio.measuredDelayMs ?? 0);
    return () => transport.setDelay(0);
  }, [audio.measuredDelayMs, audio.device, audio.driver]);

  return (
    <>
      <button
        ref={button}
        type="button"
        className="status-delay"
        data-unsure={unsure}
        aria-haspopup="dialog"
        aria-expanded={left !== null}
        onClick={() => setLeft(left === null ? button.current!.getBoundingClientRect().left : null)}
        title={left !== null ? undefined : unsure
          ? t("Bluetooth adds a delay the system doesn't report. Click to measure it.")
          : t("Sound delay: how long the sound takes from Label to your ears. Click to measure it.")}
      >
        {t("Delay {ms}", { ms: shownDelay(audio) })}
      </button>
      {left !== null && (
        <DelayPanel
          key={`${audio.driver}|${audio.device}`}
          audio={audio}
          left={left}
          onError={onError}
          onClose={(refocus) => {
            setLeft(null);
            if (refocus) button.current?.focus();
          }}
        />
      )}
    </>
  );
}
