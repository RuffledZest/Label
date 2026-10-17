import { useMemo, useRef } from "react";
import { send } from "../bridge/client";
import type { Command, ProjectState } from "../bridge/protocol";
import { transport } from "./transport";

export type SwitchCommand = Extract<Command, { type: "project.new" | "project.open" }>;

type Deps = {
  project: ProjectState | null;
  selectedClipId: string | null;
  setSelectedClipId: (id: string | null) => void;
  report: (reply: { ok: boolean; error?: string; warnings?: string[] }) => void;
  /** New/Open go through the unsaved-changes check. */
  switchSong: (command: SwitchCommand) => void;
  openAudioSettings: () => void;
  openExport: () => void;
  toggleMixer: () => void;
  openPlugins: () => void;
};

/** Everything the menus and keyboard shortcuts can do, in one place so they never drift apart. */
export function useActions(deps: Deps) {
  const ref = useRef(deps);
  ref.current = deps;

  return useMemo(() => {
    const d = () => ref.current;
    const trackOf = (clipId: string | null) =>
      clipId ? d().project?.tracks.find((t) => t.clips.some((c) => c.id === clipId))?.id : undefined;
    const run = async (command: Command) => d().report(await send(command));

    return {
      newSong: () => d().switchSong({ type: "project.new" }),
      open: () => d().switchSong({ type: "project.open" }),
      save: () => run({ type: "project.save" }),
      saveAs: () => run({ type: "project.saveAs" }),
      importAudio: () => run({ type: "project.import" }),
      audioSettings: () => d().openAudioSettings(),
      exportSong: () => d().openExport(),
      toggleMixer: () => d().toggleMixer(),
      plugins: () => d().openPlugins(),
      undo: () => run({ type: "edit.undo" }),
      redo: () => run({ type: "edit.redo" }),

      cut: () => {
        const id = d().selectedClipId;
        if (id) run({ type: "clip.cut", id });
      },
      copy: () => {
        const id = d().selectedClipId;
        if (id) run({ type: "clip.copy", id });
      },
      /** At the playhead, on the selected clip's track (else where it was copied from). */
      paste: async () => {
        const reply = await send({ type: "clip.paste", trackId: trackOf(d().selectedClipId), start: transport.positionNow() });
        if (reply.ok) d().setSelectedClipId(reply.id);
        d().report(reply);
      },
      duplicate: async () => {
        const id = d().selectedClipId;
        if (!id) return;
        const reply = await send({ type: "clip.duplicate", id });
        if (reply.ok) d().setSelectedClipId(reply.id);
        d().report(reply);
      },
      deleteClip: () => {
        const id = d().selectedClipId;
        if (id) run({ type: "clip.delete", id });
      },
      split: () => {
        const id = d().selectedClipId;
        if (id) run({ type: "clip.split", id, time: transport.positionNow() });
      },

      togglePlay: () => run({ type: "transport.toggle" }),
      goToStart: () => {
        transport.setLocal({ position: 0 });
        send({ type: "transport.seek", time: 0 });
      },
    };
  }, []);
}

export type Actions = ReturnType<typeof useActions>;
