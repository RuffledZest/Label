import { useEffect, useState } from "react";
import { isConnected, on, send } from "../bridge/client";
import type { ProjectState } from "../bridge/protocol";

/** The open song, kept in sync with the engine's "project.state" broadcasts. */
export function useProject(): ProjectState | null {
  const [state, setState] = useState<ProjectState | null>(null);

  useEffect(() => {
    if (!isConnected()) return;
    const off = on("project.state", (text) => setState(JSON.parse(text) as ProjectState));
    // Events sent before the WebView was visible are dropped, so ask once.
    send({ type: "project.state" }).then((reply) => reply.ok && setState(reply.state));
    return off;
  }, []);

  return state;
}
