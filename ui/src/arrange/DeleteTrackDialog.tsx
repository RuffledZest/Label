import { useEffect, useSyncExternalStore } from "react";
import { send } from "../bridge/client";
import type { TrackState } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";
import { askToDelete, deleteAsked, forgetPressedTrack, watchPressedTrack } from "./deleteTrack";

/** "Delete Vocal 1?": asked before a track with something on it goes (deleteTrack.ts). */
export function DeleteTrackDialog({ tracks, selection, onNotice }: { tracks: TrackState[]; selection: string[]; onNotice: (message: string) => void }) {
  const asked = useSyncExternalStore(deleteAsked.subscribe, deleteAsked.current);
  const track = tracks.find((x) => x.id === asked);
  useEffect(() => {
    return watchPressedTrack(window);
  }, []);
  useEffect(() => {
    forgetPressedTrack();
  }, [selection]);
  if (!track) return null;

  const close = () => askToDelete(null);
  const remove = async () => {
    close();
    const reply = await send({ type: "track.delete", id: track.id });
    if (!reply.ok) onNotice(reply.error);
  };
  return (
    <Dialog
      title={t("Delete “{name}”?", { name: track.name })}
      onCancel={close}
      actions={[
        { label: t("Cancel"), onClick: close },
        { label: track.kind === "folder" ? t("Delete Folder and Its Tracks") : t("Delete Track"), kind: "danger", onClick: () => void remove() },
      ]}
    >
      <p>{what(track, tracks)} {t("Undo (Ctrl+Z) brings it back.")}</p>
    </Dialog>
  );
}

function what(track: TrackState, tracks: TrackState[]) {
  if (track.kind === "folder") {
    const count = tracks.filter((x) => x.parent === track.id).length;
    return count === 1 ? t("The folder and the track in it are removed.") : t("The folder and the {count} tracks in it are removed.", { count });
  }
  if (track.kind === "bus") return t("The bus and its effects are removed, and the sends to it.");
  const count = track.clips.length;
  return count === 1 ? t("The track and its clip are removed.") : t("The track and its {count} clips are removed.", { count });
}
