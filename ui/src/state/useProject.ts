import { useEffect, useState } from "react";
import { isConnected, on, send } from "../bridge/client";
import type { ProjectState } from "../bridge/protocol";
import { applyPatch } from "./projectPatch";

/** The open song, kept in sync with the engine: the whole song ("project.state"), then what
    changed ("project.patch", applied to it). */
export function useProject(): ProjectState | null {
  const [state, setState] = useState<ProjectState | null>(null);

  useEffect(() => {
    if (!isConnected()) return;
    let shown: ProjectState | null = null;
    let asking = false;
    const show = (s: ProjectState) => {
      shown = s;
      setState(s);
    };
    // Events sent before the WebView was visible are dropped, so ask for the whole song once, and
    // again whenever a patch doesn't follow what is shown. It comes as a "project.state" event;
    // patches before it are dropped meanwhile (it has what they carry).
    const askForAll = () => {
      if (asking) return;
      asking = true;
      send({ type: "project.resend" }).finally(() => {
        asking = false;
      });
    };
    const offState = on("project.state", show);
    const offPatch = on("project.patch", (patch) => {
      const next = applyPatch(shown, patch);
      if (next) show(next);
      else askForAll();
    });
    askForAll();
    return () => {
      offState();
      offPatch();
    };
  }, []);

  return state;
}
