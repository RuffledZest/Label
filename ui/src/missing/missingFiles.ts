// Audio files the song plays that aren't there: whether there are any, and the requests to open the
// window that finds them (the status bar, a clip's menu). No React here, so tests/ui can run it.
import type { ProjectState } from "../bridge/protocol";

/** How many of the song's clips, folders of takes, drum pads and samplers have their audio missing. */
export const missingAudio = (project: Pick<ProjectState, "tracks">) =>
  project.tracks.reduce(
    (n, track) =>
      n +
      track.clips.filter((c) => (c.kind === "audio" || c.kind === "takes") && c.missing).length +
      track.plugins.reduce((m, p) => m + (p.pads ?? []).filter((pad) => pad.missing).length + (p.sound?.missing ? 1 : 0), 0),
    0,
  );

const requests = new EventTarget();
export const requestMissingFiles = () => void requests.dispatchEvent(new Event("open"));
export function onMissingFilesRequest(handler: () => void) {
  requests.addEventListener("open", handler);
  return () => requests.removeEventListener("open", handler);
}
