import { useSyncExternalStore } from "react";
import { t } from "../i18n/i18n";
import { keyUses } from "../keys/keyLog";

const time = (at: number) => new Date(at).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" });

/** Undo History → Keys pressed: each shortcut key since Label started and what it did, the newest first. */
export function KeyList() {
  const uses = useSyncExternalStore(keyUses.subscribe, keyUses.current);
  if (!uses.length) return <p className="history-hint">{t("No shortcut key has been pressed yet.")}</p>;
  return (
    <>
      <ol className="history-list" aria-label={t("Keys pressed")}>
        {[...uses].reverse().map((use) => (
          <li key={use.n} className="history-key">
            <kbd>{use.chord}</kbd>
            <span className="history-name">
              {use.text}
              {use.times > 1 && ` ×${use.times}`}
            </span>
            <time className="history-now">{time(use.at)}</time>
          </li>
        ))}
      </ol>
      <p className="history-hint">{t("The newest first. Label keeps this list only until it closes.")}</p>
    </>
  );
}
