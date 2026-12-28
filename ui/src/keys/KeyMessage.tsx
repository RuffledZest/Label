import { useEffect, useState, useSyncExternalStore } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { keyMessages, keyUses, type KeyUse } from "./keyLog";
import "./keyMessage.css";

const SHOWN_MS = 1800;

/** What the key just pressed did, at the bottom right for a moment. The next key's takes its place. */
export function KeyMessage() {
  const last = useSyncExternalStore(keyUses.subscribe, keyUses.current).at(-1);
  const on = useSyncExternalStore(keyMessages.subscribe, keyMessages.current);
  const [showing, setShowing] = useState<KeyUse | null>(null);

  useEffect(() => {
    if (!last) return;
    setShowing(last.shown ? last : null);
    const timer = setTimeout(() => setShowing(null), SHOWN_MS);
    return () => clearTimeout(timer);
  }, [last]);

  return (
    <div className="key-message-place" role="status">
      {on && showing && (
        <div className="key-message">
          <kbd>{showing.chord}</kbd>
          <span className="key-message-text">{showing.text}</span>
          {showing.times > 1 && <span className="key-message-times">×{showing.times}</span>}
        </div>
      )}
    </div>
  );
}

/** Settings → Shortcuts: whether those messages appear. */
export function KeyMessagesSetting({ onError }: { onError: (message: string) => void }) {
  const on = useSyncExternalStore(keyMessages.subscribe, keyMessages.current);
  const change = async (next: boolean) => {
    keyMessages.set(next);
    const reply = await send({ type: "keys.set", messages: next });
    if (reply.ok) return;
    keyMessages.set(!next);
    onError(reply.error);
  };
  return (
    <label className="key-messages-setting">
      <input type="checkbox" checked={on} onChange={(e) => void change(e.target.checked)} />
      {t("Show a short message when a key does something")}
    </label>
  );
}
