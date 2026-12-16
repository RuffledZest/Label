import type { ProjectPatch, ProjectState } from "../bridge/protocol";

/** The song after a project.patch, or null when the patch doesn't follow `state` (a send was
    missed, e.g. while the window was hidden): then the whole song has to be asked for again.
    Tracks the patch doesn't name stay the same objects, so what draws them can skip them. */
export function applyPatch(state: ProjectState | null, patch: ProjectPatch): ProjectState | null {
  if (state === null || state.seq !== patch.base) return null;

  const changed = new Map(patch.changed.map((t) => [t.id, t]));
  if (patch.changed.some((t) => !state.tracks.some((s) => s.id === t.id))) return null;

  const { changed: _changed, base: _base, ...song } = patch;
  return { ...song, tracks: state.tracks.map((t) => changed.get(t.id) ?? t) };
}

/** Whether a whole song from a command's reply is as new as what is shown (sends after it carry a
    higher seq; a reply has the seq of the last send before it). */
export function isNewer(reply: ProjectState, shown: ProjectState | null): boolean {
  return shown === null || (reply.seq ?? 0) >= (shown.seq ?? 0);
}
