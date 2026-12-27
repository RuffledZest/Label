import { t } from "../i18n/i18n";
import "./silentPhrases.css";

type SilentPhrasesProps = {
  /** VocalState.silent: flat [start, end, couldn't be sung?, ...] in timeline seconds. */
  silent: number[];
  /** The part of the song shown here (timeline seconds). */
  from: number;
  to: number;
  /** Where a time is, in px from the left. */
  toX: (seconds: number) => number;
};

/** Hatching over the phrases of a vocal clip that are silent for now: still being rendered, or (in red)
    ones the voice couldn't sing. It waits a moment before it shows, so a phrase that renders at once
    doesn't flicker on every edit. The first of each kind says what it is, where there's room. */
export function SilentPhrases({ silent, from, to, toX }: SilentPhrasesProps) {
  const spans = [];
  const seen = new Set<string>();
  const said = new Set<number>();
  for (let i = 0; i + 2 < silent.length; i += 3) {
    const start = Math.max(from, silent[i]);
    const end = Math.min(to, silent[i + 1]);
    if (end <= start) continue;
    // By its time, not its place in the list: the ones after a finished phrase stay as they are.
    // (Two voices singing the same phrase: one mark.)
    const key = `${silent[i]} ${silent[i + 1]} ${silent[i + 2]}`;
    if (seen.has(key)) continue;
    seen.add(key);
    const kind = silent[i + 2];
    const first = !said.has(kind);
    said.add(kind);
    const left = toX(start);
    spans.push(
      <div key={key} className="silent-phrase" data-failed={kind === 1 || undefined} style={{ left, width: Math.max(2, toX(end) - left) }} aria-hidden="true">
        {first && <span>{kind === 1 ? t("Couldn't sing") : t("Preparing…")}</span>}
      </div>,
    );
  }
  return <>{spans}</>;
}
