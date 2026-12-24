import { useEffect, useMemo, useRef, useState } from "react";
import { t } from "../i18n/i18n";
import { isComposing } from "../i18n/composing";
import { findCommands, withUsed, type Findable } from "./commandSearch";
import "./commandFinder.css";

/** The commands used last, while the app runs. */
let recent: string[] = [];

/** Find a command by typing part of its name (Ctrl+Shift+P): ↑↓ choose, Enter does it, Escape closes. */
export function CommandFinder({ commands, onClose }: { commands: Findable[]; onClose: () => void }) {
  const dialog = useRef<HTMLDialogElement>(null);
  const list = useRef<HTMLDivElement>(null);
  const [typed, setTyped] = useState("");
  const [at, setAt] = useState(0);
  const found = useMemo(() => findCommands(commands, typed, recent), [commands, typed]);
  const chosen = Math.min(at, found.length - 1);

  useEffect(() => {
    const element = dialog.current!;
    if (!element.open) element.showModal();
    return () => element.close();
  }, []);

  useEffect(() => {
    list.current?.querySelector('[aria-selected="true"]')?.scrollIntoView({ block: "nearest" });
  }, [chosen, found]);

  const run = (command: Findable | undefined) => {
    if (!command) return;
    recent = withUsed(recent, command.id);
    onClose();
    // Once this has closed and given the keyboard back: some commands open a window of their own.
    setTimeout(command.run);
  };

  return (
    <dialog
      ref={dialog}
      className="dialog command-finder"
      aria-label={t("Find a command")}
      onCancel={(e) => {
        e.preventDefault();
        onClose();
      }}
      onPointerDown={(e) => {
        if (e.target === e.currentTarget) onClose(); // outside it
      }}
      onKeyDown={(e) => {
        e.stopPropagation();
        if (isComposing(e.nativeEvent)) return;
        const step = { ArrowDown: 1, ArrowUp: -1, PageDown: 8, PageUp: -8 }[e.key];
        if (step !== undefined) {
          e.preventDefault();
          // The arrows go round; a page stops at the ends.
          const next = chosen + step;
          setAt(Math.abs(step) === 1 ? (next + found.length) % Math.max(1, found.length) : Math.max(0, Math.min(found.length - 1, next)));
        } else if (e.key === "Enter") {
          e.preventDefault();
          run(found[chosen]);
        }
      }}
    >
      <input
        autoFocus
        role="combobox"
        aria-expanded="true"
        aria-controls="command-list"
        aria-activedescendant={found.length ? `command-${chosen}` : undefined}
        aria-label={t("Find a command")}
        placeholder={t("Type what you want to do")}
        value={typed}
        onChange={(e) => {
          setTyped(e.target.value);
          setAt(0);
        }}
      />
      <div ref={list} id="command-list" className="command-list" role="listbox" aria-label={t("Commands")}>
        {found.map((c, i) => (
          <div key={c.id} id={`command-${i}`} className="command-row" role="option" aria-selected={i === chosen} onPointerMove={() => setAt(i)} onClick={() => run(c)}>
            <span className="command-label">{c.label}</span>
            <span className="command-group">{c.group}</span>
            {c.keys && <kbd>{c.keys}</kbd>}
          </div>
        ))}
      </div>
      {found.length === 0 && <p className="command-none">{t("No command has that in its name.")}</p>}
    </dialog>
  );
}
