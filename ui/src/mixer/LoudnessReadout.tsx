import { useEffect, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { transport } from "../state/transport";
import { EMPTY_LOUDNESS, loudnessText } from "./loudness";

/** The master strip's loudness (mixing step 5): integrated LUFS large, momentary and
    short-term under it, true peak; click to start integrated and the peak again. */
export function LoudnessReadout() {
  const [text, setText] = useState(() => loudnessText(transport.get().loudness ?? EMPTY_LOUDNESS));

  useEffect(
    () =>
      transport.subscribe((t) => {
        if (!t.loudness) return;
        const next = loudnessText(t.loudness);
        setText((prev) => (JSON.stringify(prev) === JSON.stringify(next) ? prev : next));
      }),
    [],
  );

  if (!text.measured)
    return (
      <p className="loudness loudness-off">
        {t("Loudness isn't measured while 32 or more outputs are open. Choose an output pair in Audio settings.")}
      </p>
    );

  return (
    <button
      type="button"
      className="loudness"
      title={t("Loudness of everything Label plays out (EBU R128), the click and monitored inputs included. Integrated: since playback started at the top; M: the last 0.4 s; S: the last 3 s; TP: true peak. Click to start again.")}
      aria-label={t("Loudness: integrated {integrated} LUFS, momentary {momentary}, short-term {shortTerm}, true peak {truePeak} dBTP. Reset", { integrated: text.integrated, momentary: text.momentary, shortTerm: text.shortTerm, truePeak: text.truePeak })}
      onClick={() => {
        send({ type: "loudness.reset" });
        setText((prev) => ({ ...prev, integrated: "–", truePeak: "–", over: false }));
      }}
    >
      <span className="loudness-integrated">
        {text.integrated}
        <span className="loudness-unit"> LUFS</span>
      </span>
      <span className="loudness-row">
        <span>M {text.momentary}</span>
        <span>S {text.shortTerm}</span>
      </span>
      <span className="loudness-row" data-over={text.over}>
        TP {text.truePeak}
      </span>
    </button>
  );
}
