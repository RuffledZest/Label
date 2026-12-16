import { useEffect, useState } from "react";
import { isConnected, on, send } from "../bridge/client";
import type { ProjectState } from "../bridge/protocol";
import { applyPatch, isNewer } from "./projectPatch";

/** The open song, kept in sync with the engine: the whole song ("project.state"), then what
    changed ("project.patch", applied to it). */
export function useProject(): ProjectState | null {
  const [state, setState] = useState<ProjectState | null>(null);

  useEffect(() => {
    if (!isConnected()) return;
    let shown: ProjectState | null = null;
    const show = (s: ProjectState) => {
      shown = s;
      setState(s);
    };
    // Events sent before the WebView was visible are dropped, so ask once, and again whenever a
    // patch doesn't follow what is shown.
    const askForAll = () => {
      send({ type: "project.state" }).then((reply) => {
        if (reply.ok && isNewer(reply.state, shown)) show(reply.state);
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
