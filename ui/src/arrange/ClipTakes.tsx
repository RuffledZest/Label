import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { MidiClipState } from "../bridge/protocol";
import { Menu } from "../components/Menu";
import { takeMenuItems } from "./midiTakes";

type Props = {
  clip: MidiClipState & { takes: { count: number; current: number } };
  onNotice?: (message: string) => void;
};

/**
 * A loop-recorded MIDI clip's takes (arranging step 6c): a badge on the clip naming the take that
 * plays ("Take 2/3"); it opens a menu to play another take, delete this one, or keep only this one.
 */
export function ClipTakes({ clip, onNotice }: Props) {
  const items = takeMenuItems(clip.takes, (command) =>
    void send({ ...command, id: clip.id }).then((reply) => {
      if (!reply.ok && reply.error) onNotice?.(reply.error);
    }),
  );

  return (
    <span className="clip-tools clip-take-tools" onPointerDown={(e) => e.stopPropagation()} onDoubleClick={(e) => e.stopPropagation()}>
      <Menu
        label={t("Clip {name}, take {take} of {count}", { name: clip.name, take: clip.takes.current + 1, count: clip.takes.count })}
        items={items}
        buttonClassName="clip-take-button"
        buttonContent={
          <>
            {t("Take {take}", { take: `${clip.takes.current + 1}/${clip.takes.count}` })}
            <span aria-hidden="true"> ▾</span>
          </>
        }
      />
    </span>
  );
}
