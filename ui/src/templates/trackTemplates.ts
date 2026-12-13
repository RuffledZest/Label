import { useEffect, useState } from "react";
import { send } from "../bridge/client";

// The user's track templates, shared by the + Track menu and the track menu's Save as Track Template.
let names: string[] = [];
const listeners = new Set<(names: string[]) => void>();

export async function refreshTrackTemplates() {
  const reply = await send({ type: "trackTemplate.list" });
  if (!reply.ok) return;
  names = reply.templates;
  listeners.forEach((l) => l(names));
}

export function useTrackTemplates() {
  const [list, setList] = useState(names);
  useEffect(() => {
    listeners.add(setList);
    void refreshTrackTemplates();
    return () => {
      listeners.delete(setList);
    };
  }, []);
  return list;
}
