import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { PluginState, ProjectState, TrackState } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { EffectControls } from "./EffectControls";
import { PresetBar } from "./PresetBar";

/** Generic editor for any effect, in a dialog: its presets, A/B and controls. */
export function EffectEditor({
  plugin,
  tracks,
  songKey,
  onClose,
  onNotice,
}: {
  plugin: PluginState;
  /** The song's tracks, for the sidechain key's names and the drum pads' track. */
  tracks: Pick<TrackState, "id" | "name" | "plugins">[];
  songKey: ProjectState["key"];
  onClose: () => void;
  onNotice: (m: string) => void;
}) {
  return (
    <Dialog
      title={plugin.name}
      onCancel={onClose}
      actions={[
        {
          label: plugin.enabled ? t("Bypass") : t("Turn On"),
          onClick: () => send({ type: "plugin.setEnabled", id: plugin.id, on: !plugin.enabled }),
        },
        { label: t("Done"), kind: "primary", onClick: onClose },
      ]}
    >
      <PresetBar plugin={plugin} onNotice={onNotice} />
      <EffectControls plugin={plugin} tracks={tracks} songKey={songKey} onNotice={onNotice} />
    </Dialog>
  );
}
