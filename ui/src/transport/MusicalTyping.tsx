import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { setLivePlay } from "./livePlay";
import { applyControl, DEFAULT_TYPING, KIT_TYPING, noteFor, octaveName, SUSTAIN_KEY, takesKey, type TypingState } from "./typingKeys";

/**
 * Musical typing: while on (Ctrl+K, or the status line's ×), the computer's keys play notes on
 * Label's MIDI input, the same path a MIDI keyboard takes: armed instrument tracks play them and
 * record them. A S D F G H J K are the white keys from C, W E T Y U O P the black ones, Z/X change
 * the octave, C/V the velocity, Tab is the sustain pedal. Ctrl, Alt and Space combinations stay
 * shortcuts. On a drum kit the keys start at its first pad, with an octave of its own.
 *
 * The keys are caught before anything else sees them (a capture listener on the window), so the
 * letter shortcuts (S split, K click, L loop...) wait while it's on. Every held note is let go when
 * the mode goes off or the window loses focus, so no note hangs.
 */
export function MusicalTyping({ on, onClose, anyArmed, kit }: { on: boolean; onClose: () => void; anyArmed: boolean; /** The keys play a drum kit. */ kit: boolean }) {
  const [states, setStates] = useState<{ keys: TypingState; kit: TypingState }>({ keys: DEFAULT_TYPING, kit: KIT_TYPING });
  const which = kit ? "kit" : "keys";
  const state = states[which];
  const whichRef = useRef<"kit" | "keys">(which);
  whichRef.current = which;
  const stateRef = useRef(state);
  stateRef.current = state;
  const held = useRef(new Map<string, number>());
  const [sustain, setSustain] = useState(false);
  const sustainRef = useRef(false);

  useEffect(() => setLivePlay({ typing: on ? state : null }), [on, state]);

  useEffect(() => {
    if (!on) return;

    const showHeld = () => setLivePlay({ held: [...held.current.values()] });

    const pedal = (down: boolean) => {
      if (sustainRef.current === down) return;
      sustainRef.current = down;
      setSustain(down);
      void send({ type: "midi.controller", controller: 64, value: down ? 127 : 0 });
    };

    const releaseAll = () => {
      held.current.clear();
      showHeld();
      pedal(false);
      void send({ type: "midi.releaseAll" });
    };

    const onDown = (e: KeyboardEvent) => {
      const target = e.target as HTMLElement;
      if (target.closest("input:not([type=range]), textarea, [contenteditable='true'], dialog, [role=menu]")) return;
      if (!takesKey(e)) return;
      e.preventDefault();
      e.stopImmediatePropagation();
      if (e.code === SUSTAIN_KEY) return pedal(true);
      if (e.repeat || held.current.has(e.code)) return;

      const note = noteFor(e.code, stateRef.current);
      if (note === null) {
        const changed = whichRef.current;
        setStates((all) => ({ ...all, [changed]: applyControl(e.code, all[changed]) }));
        return;
      }
      held.current.set(e.code, note);
      showHeld();
      void send({ type: "midi.note", note, velocity: stateRef.current.velocity / 127 });
    };

    const onUp = (e: KeyboardEvent) => {
      if (e.code === SUSTAIN_KEY && sustainRef.current) {
        e.preventDefault();
        e.stopImmediatePropagation();
        return pedal(false);
      }
      const note = held.current.get(e.code);
      if (note === undefined) return;
      e.preventDefault();
      e.stopImmediatePropagation();
      held.current.delete(e.code);
      showHeld();
      void send({ type: "midi.note", note, velocity: 0 });
    };

    window.addEventListener("keydown", onDown, true);
    window.addEventListener("keyup", onUp, true);
    window.addEventListener("blur", releaseAll);
    return () => {
      window.removeEventListener("keydown", onDown, true);
      window.removeEventListener("keyup", onUp, true);
      window.removeEventListener("blur", releaseAll);
      releaseAll();
    };
  }, [on]);

  if (!on) return null;

  return (
    <div className="musical-typing" role="status" aria-label={t("Musical typing")}>
      <svg className="musical-typing-icon" viewBox="0 0 14 10" aria-hidden="true">
        <rect x="0.5" y="0.5" width="13" height="9" rx="1.5" />
        <path d="M4.5 0.5v5.5M9.5 0.5v5.5M7 6v3.5M2 6v3.5M12 6v3.5" />
      </svg>
      <span className="musical-typing-text">
        <strong>{t("Musical typing")}</strong> {octaveName(state)} · {t("velocity {value}", { value: state.velocity })}
        {sustain && <span className="musical-typing-sustain"> · {t("sustain")}</span>}
        <span className="musical-typing-help"> · {t("A–L and W–P play · Z/X octave · C/V velocity · Tab sustain")}</span>
        {!anyArmed && <span className="musical-typing-warning"> · {t("select or arm an instrument or vocal track to hear it")}</span>}
      </span>
      <button type="button" className="notice-close musical-typing-close" aria-label={t("Turn musical typing off (Ctrl+K)")} title={t("Turn off (Ctrl+K)")} onClick={onClose}>
        <svg viewBox="0 0 12 12" aria-hidden="true">
          <path d="M3 3l6 6M9 3l-6 6" />
        </svg>
      </button>
    </div>
  );
}
