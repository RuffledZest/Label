import { useCallback, useEffect, useState } from "react";
import { send } from "../bridge/client";
import { parseOverrides, type KeyOverrides } from "./keymap";

// The changes in use now, for handlers that read keys as they're pressed (the piano roll's), so
// they needn't be passed down. Defaults where no app loaded them (the Label Vocal plugin).
let current: KeyOverrides = {};
export const currentKeyOverrides = () => current;

/** The user's shortcut changes, loaded from Label's settings at start and saved on each change. */
export function useKeyBindings(onError: (message: string) => void) {
  const [overrides, setOverrides] = useState<KeyOverrides>({});
  current = overrides;

  useEffect(() => {
    void send({ type: "keys.get" }).then((r) => {
      if (r.ok) setOverrides(parseOverrides(r.bindings));
    });
  }, []);

  const change = useCallback(
    (next: KeyOverrides) => {
      setOverrides(next);
      void send({ type: "keys.set", bindings: next as Record<string, string[]> }).then((r) => {
        if (!r.ok) onError(r.error);
      });
    },
    [onError],
  );

  return { overrides, change };
}
