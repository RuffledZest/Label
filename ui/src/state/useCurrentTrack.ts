import { useCallback, useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { ProjectState } from "../bridge/protocol";
import { nextCurrentTrack } from "./currentTrack";

/** The current track (state/currentTrack.ts) and choosing one; tells the engine, whose MIDI input follows it. */
export function useCurrentTrack(project: ProjectState | null, selection: string[]) {
  const [current, setCurrent] = useState<string | null>(null);
  const previousIds = useRef<string[] | null>(null);
  const previousSelection = useRef(selection);
  const previousSong = useRef<string | null>(null);

  const tracks = project?.tracks;
  const song = project ? `${project.path ?? ""}|${project.untitled}` : null;

  useEffect(() => {
    if (!tracks) return;
    // A different song: start over (its tracks aren't "added").
    const sameSong = song === previousSong.current;
    previousSong.current = song;
    const selectionChanged = selection !== previousSelection.current;
    previousSelection.current = selection;
    // Read now: React runs the updater later, after the ref below has moved on.
    const before = sameSong ? previousIds.current : null;
    previousIds.current = tracks.map((t) => t.id);
    setCurrent((c) => nextCurrentTrack(sameSong ? c : null, tracks, before, selection, selectionChanged));
  }, [tracks, selection, song]);

  // Tell the engine (again after any change to the track list: a new song starts with none).
  const trackKey = tracks?.map((t) => t.id).join(",") ?? "";
  useEffect(() => {
    if (tracks) void send({ type: "midi.setCurrentTrack", id: current });
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [current, trackKey]);

  const choose = useCallback((id: string) => setCurrent(id), []);
  return [current, choose] as const;
}
