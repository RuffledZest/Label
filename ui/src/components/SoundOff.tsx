import { useEffect, useRef, useState } from "react";
import { on, send } from "../bridge/client";
import type { TrackState } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { loudestTrack } from "../state/loudest";
import { transport } from "../state/transport";

/** Says that Label turned the sound off because it was dangerously loud (engine/dsp/OutputGuard),
    and brings it back. It stays until the sound is on again: a silent Label must say why. */
export function SoundOff({ tracks }: { tracks: TrackState[] }) {
  const [off, setOff] = useState<{ track: string | null } | null>(null);
  const now = useRef(tracks);
  now.current = tracks;

  useEffect(() => on("audio.guard", (e) => setOff(e.off ? { track: loudestTrack(now.current, transport.get().levels) } : null)), []);

  // The word that the sound is off can come before the meters' numbers for it: look again as they arrive.
  const unnamed = off !== null && off.track === null;
  useEffect(() => {
    if (!unnamed) return;
    return transport.subscribe(() => {
      const track = loudestTrack(now.current, transport.get().levels);
      if (track) setOff((was) => was && { track });
    });
  }, [unnamed]);

  if (!off) return null;

  return (
    <div className="notice sound-off" role="alert">
      <span>
        <strong>{t("Label turned the sound off: it was dangerously loud.")}</strong>{" "}
        {off.track ? t("“{track}” is the loudest track. Turn it down first.", { track: off.track }) : t("Check the effects and faders first.")}
      </span>
      <button type="button" className="dialog-button" onClick={() => void send({ type: "audio.turnOn" })}>
        {t("Turn Sound On")}
      </button>
    </div>
  );
}
