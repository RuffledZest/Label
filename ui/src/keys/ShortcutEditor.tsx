import { useEffect, useState } from "react";
import { assign, chordOf, commandById, conflictsOf, keyCommands, keysFor, reset, type Chord, type CommandId, type KeyOverrides } from "./keymap";
import { pieces, t } from "../i18n/i18n";
import "./keys.css";

type Props = { overrides: KeyOverrides; onChange: (next: KeyOverrides) => void };

/**
 * Settings → Shortcuts (arranging step 7c): every keyboard command with its keys, the piano roll's too. "Change" waits
 * for the next key press (Escape, or Cancel, leaves it as it was); a key another command uses is
 * moved only after saying which one. "Reset" per command, and "Reset All" for everything, so a
 * change can always be taken back.
 */
export function ShortcutEditor({ overrides, onChange }: Props) {
  const [listening, setListening] = useState<CommandId | null>(null);
  const [pending, setPending] = useState<{ id: CommandId; chord: Chord; others: CommandId[] } | null>(null);

  useEffect(() => {
    if (!listening) return;
    const onKey = (e: KeyboardEvent) => {
      e.preventDefault();
      e.stopPropagation();
      if (e.key === "Escape" && !e.ctrlKey && !e.altKey && !e.shiftKey && !e.metaKey) return setListening(null);
      const chord = chordOf(e);
      if (!chord) return; // a modifier on its own: wait for the key
      const id = listening;
      // The piano roll keeps every Escape for itself (select nothing, close): not a key for its commands.
      if (commandById(id).scope === "pianoRoll" && chord.endsWith("Escape")) return;
      setListening(null);
      const others = conflictsOf(chord, id, overrides);
      if (others.length) setPending({ id, chord, others });
      else onChange(assign(chord, id, overrides));
    };
    window.addEventListener("keydown", onKey, true);
    return () => window.removeEventListener("keydown", onKey, true);
  }, [listening, overrides, onChange]);

  const groups = [...new Set(keyCommands.map((c) => c.group))];
  const changed = Object.keys(overrides).length > 0;

  return (
    <div className="shortcut-editor">
      <p className="shortcut-editor-intro">
        {t("Click Change, then press the new keys. Escape (alone) cancels. The piano roll's keys can share a key with the timeline's clip commands, which wait while it's open.")}
      </p>
      {pending && (
        <div className="shortcut-conflict" role="alert">
          <span>
            {pieces("{key} is used by {others}. Use it for “{command}” instead?").map((p, i) =>
              typeof p === "string" ? p
                : p.slot === "key" ? <kbd key={i}>{pending.chord}</kbd>
                : p.slot === "others" ? pending.others.map((o) => t("“{command}”", { command: t(commandById(o).label) })).join(t(" and "))
                : t(commandById(pending.id).label))}
          </span>
          <span className="shortcut-conflict-actions">
            <button type="button" className="settings-button" onClick={() => setPending(null)}>
              {t("Keep as it was")}
            </button>
            <button
              type="button"
              className="settings-button"
              data-primary="true"
              onClick={() => {
                onChange(assign(pending.chord, pending.id, overrides));
                setPending(null);
              }}
            >
              {t("Use it here")}
            </button>
          </span>
        </div>
      )}
      {groups.map((group) => (
        <section key={group} className="shortcut-editor-group" aria-label={t(group)}>
          <h3>{t(group)}</h3>
          <ul>
            {keyCommands
              .filter((c) => c.group === group)
              .map((c) => {
                const keys = keysFor(c.id, overrides);
                const isChanged = c.id in overrides;
                return (
                  <li key={c.id} className="shortcut-editor-row" data-command={c.id} data-changed={isChanged}>
                    <span className="shortcut-editor-label">{t(c.label)}</span>
                    <span className="shortcut-editor-keys" aria-live="polite">
                      {listening === c.id ? (
                        <em>{t("Press keys…")}</em>
                      ) : keys.length ? (
                        keys.map((k) => <kbd key={k}>{k}</kbd>)
                      ) : (
                        <em>{t("None")}</em>
                      )}
                    </span>
                    <span className="shortcut-editor-actions">
                      {listening === c.id ? (
                        <button type="button" className="settings-button" onClick={() => setListening(null)}>
                          {t("Cancel")}
                        </button>
                      ) : (
                        <button type="button" className="settings-button" aria-label={t("Change the keys for {command}", { command: t(c.label) })} onClick={() => setListening(c.id)}>
                          {t("Change")}
                        </button>
                      )}
                      {isChanged && (
                        <button type="button" className="settings-button" aria-label={t("Reset {command}", { command: t(c.label) })} onClick={() => onChange(reset(c.id, overrides))}>
                          {t("Reset")}
                        </button>
                      )}
                    </span>
                  </li>
                );
              })}
          </ul>
        </section>
      ))}
      <div className="shortcut-editor-footer">
        <button type="button" className="settings-button" disabled={!changed} onClick={() => onChange({})}>
          {t("Reset All to Defaults")}
        </button>
      </div>
    </div>
  );
}
