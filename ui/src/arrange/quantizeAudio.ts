import type { ProjectState } from "../bridge/protocol";

/** Which clips "Quantize Audio…" was chosen for: a clip's menu asks, and the window draws the dialog
    (QuantizeAudioDialog). */
let asked: string[] = [];
const listeners = new Set<() => void>();

export function askToQuantize(clipIds: string[]) {
  asked = clipIds;
  listeners.forEach((l) => l());
}

export const quantizeAsked = {
  subscribe(listener: () => void) {
    listeners.add(listener);
    return () => {
      listeners.delete(listener);
    };
  },
  current: () => asked,
};

/** The grids offered, as note values; `step` in quarter notes. */
export const AUDIO_GRIDS = [
  { name: "1/4", step: 1 },
  { name: "1/8", step: 0.5 },
  { name: "1/8", triplet: true, step: 1 / 3 },
  { name: "1/16", step: 0.25 },
  { name: "1/16", triplet: true, step: 1 / 6 },
  { name: "1/32", step: 0.125 },
];

/** The audio clips among `ids` that are still in the song. */
export const audioClips = (project: Pick<ProjectState, "tracks">, ids: string[]) =>
  project.tracks.flatMap((track) => track.clips).filter((c) => c.kind === "audio" && ids.includes(c.id));
