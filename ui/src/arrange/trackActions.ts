import { send } from "../bridge/client";
import type { TrackState } from "../bridge/protocol";
import { t } from "../i18n/i18n";
import { askForHarmony } from "../vocal/harmony";
import { voiceNotice } from "../vocal/voices";
import { deleteTrack } from "./deleteTrack";

export type TrackAction = {
  /** Also what finds it in the command finder, in any language. */
  id: "duplicate" | "harmony" | "voice" | "voiceZip" | "bounce" | "freeze" | "unfreeze" | "rest" | "wake" | "delete";
  label: string;
  disabled?: boolean;
  onSelect: () => void;
};

/** What can be done to a whole track, for its menu and the command finder. */
export function trackActions(track: TrackState, onNotice: (message: string) => void, onChoose?: (id: string) => void): TrackAction[] {
  const isFolder = track.kind === "folder";
  const name = track.name;
  const make = (id: TrackAction["id"], label: string, onSelect: () => void, disabled = false): TrackAction => ({ id, label, disabled, onSelect });

  const remove = make("delete", isFolder ? t("Delete Folder and Its Tracks") : t("Delete Track"), () => void deleteTrack(track, onNotice));

  // A folder has no copy of its own yet, each bus has its own number in the song, and neither has clips.
  if (isFolder || track.kind === "bus") return [remove];

  const chooseVoice = (zip: boolean) =>
    void send({ type: "vocal.setVoice", trackId: track.id, ...(zip && { zip }) }).then((r) => {
      const notice = voiceNotice(r);
      if (notice) onNotice(notice);
    });

  return [
    make("duplicate", t("Duplicate Track"), () =>
      void send({ type: "track.duplicate", id: track.id }).then((r) => {
        if (r.ok) onChoose?.(r.id);
        else onNotice(r.error);
      })),
    ...(track.kind === "vocal" ? [
      make("harmony", t("Add Harmony…"), () => askForHarmony(track.id), track.clips.length === 0),
      make("voice", t("Add a Voice from a Folder…"), () => chooseVoice(false)),
      make("voiceZip", t("Install a Voice from ZIP…"), () => chooseVoice(true)),
    ] : []),
    // Its sound on a new audio track below it (mixing step 8); this one is muted and kept.
    make("bounce", t("Bounce in Place"), () => {
      onNotice(t("Bouncing {name}…", { name }));
      void send({ type: "track.bounce", id: track.id }).then((r) => onNotice(r.ok ? t("{name} bounced to a new track (the original is muted).", { name }) : r.error));
    }, track.clips.length === 0),
    // Plays a rendered file of its sound in place of its instrument and effects (mixing step 8).
    track.frozen
      ? make("unfreeze", t("Unfreeze Track"), () =>
          void send({ type: "track.unfreeze", id: track.id }).then((r) => onNotice(r.ok ? t("{name} plays live again.", { name }) : r.error)))
      : make("freeze", t("Freeze Track"), () => {
          onNotice(t("Freezing {name}…", { name }));
          void send({ type: "track.freeze", id: track.id }).then((r) =>
            onNotice(r.ok ? t("{name} is frozen: it plays its rendered sound, and its clips and effects are locked.", { name }) : r.error));
        }, track.clips.length === 0 || !!track.freezing),
    // Its finished sound in place of its plugins, but nothing is locked: any edit has it play live.
    ...(track.resting
      ? [make("wake", t("Play Live"), () => void send({ type: "track.wake", id: track.id }).then((r) => { if (!r.ok) onNotice(r.error); }))]
      : !track.frozen && (track.kind === "audio" || track.kind === "instrument") && track.plugins?.some((p) => p.external)
        ? [make("rest", t("Rest Now"), () =>
            void send({ type: "track.rest", id: track.id }).then((r) =>
              onNotice(!r.ok ? r.error : r.playing ? t("{name} rests once you stop the song.", { name }) : t("{name} is about to rest: a moon shows by its name.", { name }))),
            track.clips.length === 0 || !!track.freezing)]
        : []),
    remove,
  ];
}
