import { useEffect, useRef } from "react";
import { t } from "../i18n/i18n";
import { transport } from "../state/transport";

/**
 * The status bar's MIDI light: blinks when a note comes in on a MIDI keyboard or musical typing
 * (the engine's tick says so, midiIn), so it's plain whether Label hears the keyboard. Clicking
 * it opens Audio Settings on the MIDI tab. The light is set on the element directly: ticks come
 * 30 times a second and nothing else needs to re-render.
 */
export function MidiActivity({ onOpen }: { onOpen: () => void }) {
  const light = useRef<HTMLSpanElement>(null);

  useEffect(() => {
    let off: ReturnType<typeof setTimeout> | undefined;
    const unsubscribe = transport.subscribe((t) => {
      if (!t.midiIn || !light.current) return;
      light.current.dataset.on = "true";
      clearTimeout(off);
      off = setTimeout(() => light.current && (light.current.dataset.on = "false"), 160);
    });
    return () => {
      unsubscribe();
      clearTimeout(off);
    };
  }, []);

  return (
    <button type="button" className="status-midi" onClick={onOpen} title={t("MIDI in: lights when a note comes in. MIDI settings")}>
      <span ref={light} className="status-midi-light" data-on="false" aria-hidden="true" />
      MIDI
    </button>
  );
}
