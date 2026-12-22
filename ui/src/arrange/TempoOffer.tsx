import { useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { Events } from "../bridge/protocol";
import { TempoSteps } from "./TempoSteps";

type Offer = Events["tempo.offer"];

/** Rounds a detected tempo for showing: to hundredths, whole numbers without decimals. */
export function formatDetected(bpm: number) {
  const shown = Math.round(bpm * 100) / 100;
  return Number.isInteger(shown) ? String(shown) : shown.toFixed(2).replace(/0$/, "");
}

/**
 * Time and pitch step 4: the first audio file put into an empty song sounds like a tempo other
 * than the song's. A line in the status bar offers to set the song to it (Settings → Editing turns
 * offers off). It goes away when used, dismissed, or once the song's tempo changes anyway.
 * ÷2, ×2, ×2/3 and ×3/2 step the tempo offered first, for a detector that heard every other beat
 * or a beat at 160 as 106.67.
 */
export function TempoOffer({ song, songBpm, clipIds, onNotice }: { song: number; songBpm: number; clipIds: Set<string>; onNotice: (message: string) => void }) {
  const [offer, setOffer] = useState<Offer | null>(null);
  // The tempo the offer's button sets (stepped from the detected one by ÷2, ×2, ...), unrounded so
  // steps chain exactly; null while it's the detected tempo.
  const [stepped, setStepped] = useState<number | null>(null);

  useEffect(
    () =>
      on("tempo.offer", (next) => {
        setOffer(next);
        setStepped(null);
      }),
    [],
  );

  // Stale: another song, the clip gone (undone, deleted), or the tempo changed some other way.
  const stale = !!offer && (offer.song !== song || !clipIds.has(String(offer.clipId)) || Math.abs(songBpm - offer.songBpm) > 1e-6);
  useEffect(() => {
    if (stale) setOffer(null);
  }, [stale]);

  if (!offer || stale) return null;

  const bpm = stepped ?? offer.bpm;
  const use = async () => {
    const reply = await send({ type: "tempo.set", index: 0, bpm: stepped === null ? offer.bpm : Math.round(stepped * 100) / 100 });
    if (!reply.ok) onNotice(reply.error);
    setOffer(null);
  };

  return (
    <div className="tempo-offer" role="status">
      <span className="tempo-offer-dot" aria-hidden="true" />
      <span className="tempo-offer-text" title={t("{name} sounds like {bpm} BPM; the song is at {song} BPM.", { name: offer.name, bpm: formatDetected(offer.bpm), song: formatDetected(offer.songBpm) })}>
        <strong>{offer.name}</strong> {t("sounds like {bpm} BPM.", { bpm: formatDetected(offer.bpm) })}
      </span>
      <button type="button" className="tempo-offer-use" onClick={() => void use()}>
        {t("Set Song to {bpm} BPM", { bpm: formatDetected(bpm) })}
      </button>
      <TempoSteps value={bpm} min={20} max={999} onStep={setStepped} />
      <button type="button" className="notice-close tempo-offer-close" aria-label={t("Not now")} title={t("Not now")} onClick={() => setOffer(null)}>
        <svg viewBox="0 0 12 12" aria-hidden="true">
          <path d="M3 3l6 6M9 3l-6 6" />
        </svg>
      </button>
    </div>
  );
}
