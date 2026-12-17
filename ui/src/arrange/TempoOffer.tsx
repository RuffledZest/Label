import { useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import type { Events } from "../bridge/protocol";

type Offer = Events["tempo.offer"];

/** Rounds a detected tempo for showing: whole numbers as they are, others to two decimals. */
export function formatDetected(bpm: number) {
  return Number.isInteger(bpm) ? String(bpm) : bpm.toFixed(2).replace(/0$/, "");
}

/**
 * Time and pitch step 4: the first audio file put into an empty song sounds like a tempo other
 * than the song's. A line in the status bar offers to set the song to it (Settings → Editing turns
 * offers off). It goes away when used, dismissed, or once the song's tempo changes anyway.
 */
export function TempoOffer({ song, songBpm, clipIds, onNotice }: { song: number; songBpm: number; clipIds: Set<string>; onNotice: (message: string) => void }) {
  const [offer, setOffer] = useState<Offer | null>(null);

  useEffect(() => on("tempo.offer", setOffer), []);

  // Stale: another song, the clip gone (undone, deleted), or the tempo changed some other way.
  const stale = !!offer && (offer.song !== song || !clipIds.has(String(offer.clipId)) || Math.abs(songBpm - offer.songBpm) > 1e-6);
  useEffect(() => {
    if (stale) setOffer(null);
  }, [stale]);

  if (!offer || stale) return null;

  const use = async () => {
    const reply = await send({ type: "tempo.set", index: 0, bpm: offer.bpm });
    if (!reply.ok) onNotice(reply.error);
    setOffer(null);
  };

  return (
    <div className="tempo-offer" role="status">
      <span className="tempo-offer-dot" aria-hidden="true" />
      <span className="tempo-offer-text" title={`${offer.name} sounds like ${formatDetected(offer.bpm)} BPM; the song is at ${formatDetected(offer.songBpm)} BPM.`}>
        <strong>{offer.name}</strong> sounds like {formatDetected(offer.bpm)} BPM.
      </span>
      <button type="button" className="tempo-offer-use" onClick={() => void use()}>
        Set Song to {formatDetected(offer.bpm)} BPM
      </button>
      <button type="button" className="notice-close tempo-offer-close" aria-label="Not now" title="Not now" onClick={() => setOffer(null)}>
        <svg viewBox="0 0 12 12" aria-hidden="true">
          <path d="M3 3l6 6M9 3l-6 6" />
        </svg>
      </button>
    </div>
  );
}
