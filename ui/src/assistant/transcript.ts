import type { AiSavedEntry, AiSavedTool } from "../bridge/protocol.ts";
import { describeTool, readsOnly } from "./describeTool.ts";

// The chat as the engine keeps it with the song (engine/ai/Chat.h), turned into what the panel
// shows. The same lines as a live request: changes in words, looking left out unless it failed.

export type Activity = { line: string; ok: boolean; error?: string };
export type Entry =
  | { kind: "user"; text: string }
  | { kind: "note"; text: string }
  | { kind: "assistant"; text: string; activity: Activity[]; done: boolean; error?: string; stopped?: boolean; refused?: boolean };


export function activityOf(tool: AiSavedTool, beatsPerBar = 4): Activity | null {
  if (readsOnly(tool.name) && tool.ok) return null;
  return { line: describeTool(tool.name, tool.args ?? {}, beatsPerBar), ok: tool.ok, error: tool.error };
}

export function entriesFrom(saved: AiSavedEntry[], beatsPerBar = 4): Entry[] {
  return saved.flatMap((e): Entry[] => {
    if (e.role === "user") return [{ kind: "user", text: e.text }];
    if (e.role === "note") return e.text ? [{ kind: "note", text: e.text }] : [];
    if (e.role === "assistant") {
      const activity = (e.tools ?? []).map((t) => activityOf(t, beatsPerBar)).filter((a): a is Activity => a !== null);
      // A request cut short (Label closed mid-answer) shows as stopped, never as still working.
      const unfinished = !e.text && activity.length === 0 && !e.error && !e.refused;
      return [{ kind: "assistant", text: e.text ?? "", activity, done: true, error: e.error, stopped: e.stopped || unfinished, refused: e.refused }];
    }
    return [];
  });
}

/** Puts Label's note before the request it belongs to (the last user entry). */
export function withNote(list: Entry[], text: string): Entry[] {
  let at = list.length;
  for (let i = list.length - 1; i >= 0; i--)
    if (list[i].kind === "user") { at = i; break; }
  return [...list.slice(0, at), { kind: "note", text }, ...list.slice(at)];
}
