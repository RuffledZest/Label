// Audio files the song plays that aren't there: whether there are any, and the requests to open the
// window that finds them (the status bar, a clip's menu). No React here, so tests/ui can run it.
import type { ProjectState } from "../bridge/protocol";

/** The song's clips (and folders of takes) whose audio is missing. */
export const clipsMissingAudio = (project: Pick<ProjectState, "tracks">) =>
  project.tracks.reduce((n, track) => n + track.clips.filter((c) => (c.kind === "audio" || c.kind === "takes") && c.missing).length, 0);

const requests = new EventTarget();
export const requestMissingFiles = () => void requests.dispatchEvent(new Event("open"));
export function onMissingFilesRequest(handler: () => void) {
  requests.addEventListener("open", handler);
  return () => requests.removeEventListener("open", handler);
}
