import { useCallback, useEffect, useRef, useState } from "react";
import { isConnected, send } from "../bridge/client";
import type { BrowserPlace, BrowserState } from "../bridge/protocol";

/** The browser panel's places and how it was left, kept with the app's settings. */
export function useBrowser() {
  const [places, setPlaces] = useState<BrowserPlace[]>([]);
  const [state, setState] = useState<BrowserState>({ open: false, tab: "files", path: null, autoPreview: true });
  const now = useRef(state);

  useEffect(() => {
    if (!isConnected()) return;
    void send({ type: "browser.get" }).then((reply) => {
      if (!reply.ok) return;
      setPlaces(reply.places);
      now.current = { ...now.current, ...reply.state };
      setState(now.current);
    });
  }, []);

  // The places again each time it opens: a drive may have come or gone.
  const { open } = state;
  useEffect(() => {
    if (open && isConnected()) void send({ type: "browser.get" }).then((reply) => reply.ok && setPlaces(reply.places));
  }, [open]);

  const change = useCallback((change: Partial<BrowserState>) => {
    now.current = { ...now.current, ...change };
    setState(now.current);
    void send({ type: "browser.setState", state: now.current });
  }, []);
  const toggle = useCallback(() => change({ open: !now.current.open }), [change]);

  return { places, setPlaces, state, change, toggle };
}
