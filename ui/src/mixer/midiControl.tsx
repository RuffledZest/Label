import { createContext, useContext, useEffect, useRef } from "react";
import { send } from "../bridge/client";
import type { MidiControl } from "../bridge/protocol";
import { openContextMenu } from "../components/ContextMenu";
import type { MenuItem } from "../components/Menu";
import { t } from "../i18n/i18n";

/** The song's links from a MIDI keyboard's knobs and faders to parameters, and the parameter that
    is waiting for one (engine/daw/MidiControl). Given to every slider by App. */
type Links = { controls: MidiControl[]; learning: string };
const LinksContext = createContext<Links>({ controls: [], learning: "" });
export const MidiControlProvider = LinksContext.Provider;

/** What the waiting parameter is called where it was asked for: the engine only knows its key. */
let asked = { key: "", name: "" };

export const controlName = (c: MidiControl) =>
  c.channel === 1 ? t("CC {number}", { number: c.controller }) : t("CC {number}, channel {channel}", { number: c.controller, channel: c.channel });

/** What makes a slider learn a MIDI control: spread it on the input. Nothing without a key. */
export function useMidiControl(key: string | undefined, name: string) {
  const { controls, learning } = useContext(LinksContext);
  if (!key) return {};
  const linked = controls.find((c) => c.key === key);
  return {
    "data-midi": learning === key ? "learning" : linked ? "linked" : undefined,
    onContextMenu: (e: React.MouseEvent<HTMLElement>) => {
      const items: MenuItem[] = [
        {
          label: linked ? t("Learn Another MIDI Control…") : t("Learn MIDI Control…"),
          onSelect: () => {
            asked = { key, name };
            void send({ type: "midiControl.learn", key });
          },
        },
      ];
      if (linked) items.push({ label: t("Forget {control}", { control: controlName(linked) }), onSelect: () => void send({ type: "midiControl.forget", key }) });
      openContextMenu(e, name, items);
    },
  };
}

/** In the status bar while a parameter waits for a knob. Escape or × stops waiting. */
export function MidiLearnStatus({ onNotice }: { onNotice: (message: string) => void }) {
  const { controls, learning } = useContext(LinksContext);
  const waited = useRef("");

  // It was waiting and isn't any more: say what it got, if it got one.
  useEffect(() => {
    const was = waited.current;
    waited.current = learning;
    const got = was && !learning ? controls.find((c) => c.key === was) : undefined;
    if (got && asked.key === was && !cancelled) onNotice(t("{control} now moves {name}.", { control: controlName(got), name: asked.name }));
    cancelled = false;
  }, [learning, controls, onNotice]);

  useEffect(() => {
    if (!learning) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== "Escape") return;
      e.preventDefault();
      e.stopPropagation();
      cancel();
    };
    window.addEventListener("keydown", onKey, true);
    return () => window.removeEventListener("keydown", onKey, true);
  }, [learning]);

  if (!learning) return null;
  return (
    <div className="musical-typing midi-learn" role="status">
      <span className="musical-typing-text">
        <strong>{t("Move a knob or fader on your keyboard")}</strong> · {t("it will move {name} · Esc cancels", { name: asked.key === learning ? asked.name : t("this control") })}
      </span>
      <button type="button" className="notice-close musical-typing-close" aria-label={t("Stop waiting for a MIDI control (Esc)")} title={t("Cancel (Esc)")} onClick={cancel}>
        <svg viewBox="0 0 12 12" aria-hidden="true">
          <path d="M3 3l6 6M9 3l-6 6" />
        </svg>
      </button>
    </div>
  );
}

let cancelled = false;
function cancel() {
  cancelled = true;
  void send({ type: "midiControl.learn", key: null });
}
