import { useEffect, useId, useRef, useState } from "react";
import "./menu.css";

export type MenuItem =
  /** checked: one of a set of choices (a ✓ marks the current one). */
  | { label: string; shortcut?: string; disabled?: boolean; checked?: boolean; onSelect: () => void }
  | { separator: true };

/**
 * A menu button with a dropdown list. Keyboard: Enter/Space/↓ opens, ↑↓ move,
 * Home/End jump, Enter selects, Escape closes and returns focus to the button.
 */
export function Menu({ label, items, buttonClassName = "menu-button", buttonContent }: {
  label: string;
  items: MenuItem[];
  /** Style the trigger like another button (e.g. the "+ Track" button). */
  buttonClassName?: string;
  buttonContent?: React.ReactNode;
}) {
  const [open, setOpen] = useState(false);
  // Near the right edge of the window, open leftward so the list stays on screen.
  const [alignRight, setAlignRight] = useState(false);
  const buttonRef = useRef<HTMLButtonElement>(null);
  const listRef = useRef<HTMLDivElement>(null);
  const id = useId();

  const entries = () => [...(listRef.current?.querySelectorAll<HTMLButtonElement>("[role^=menuitem]:not(:disabled)") ?? [])];

  useEffect(() => {
    if (!open) return;
    entries()[0]?.focus();
    const close = (e: PointerEvent) => {
      if (!listRef.current?.contains(e.target as Node) && !buttonRef.current?.contains(e.target as Node)) setOpen(false);
    };
    window.addEventListener("pointerdown", close, true);
    return () => window.removeEventListener("pointerdown", close, true);
  }, [open]);

  const closeAndFocus = () => {
    setOpen(false);
    buttonRef.current?.focus();
  };

  return (
    <div className="menu">
      <button
        ref={buttonRef}
        type="button"
        className={buttonClassName}
        aria-haspopup="menu"
        aria-expanded={open}
        aria-controls={open ? id : undefined}
        data-open={open}
        onPointerDown={(e) => {
          // Open on press, like native menus.
          if (e.button !== 0) return;
          e.preventDefault();
          const r = e.currentTarget.getBoundingClientRect();
          setAlignRight(r.left + 260 > window.innerWidth);
          setOpen((o) => !o);
        }}
        onKeyDown={(e) => {
          if (e.key === "Enter" || e.key === " " || e.key === "ArrowDown") {
            e.preventDefault();
            e.stopPropagation();
            setOpen(true);
          }
        }}
      >
        {buttonContent ?? label}
      </button>

      {open && (
        <div
          ref={listRef}
          id={id}
          className="menu-list"
          data-align={alignRight ? "right" : "left"}
          role="menu"
          aria-label={label}
          onKeyDown={(e) => {
            e.stopPropagation(); // app shortcuts stay quiet while navigating a menu
            const list = entries();
            const at = list.indexOf(document.activeElement as HTMLButtonElement);
            const move = (i: number) => list[(i + list.length) % list.length]?.focus();
            if (e.key === "ArrowDown") (e.preventDefault(), move(at + 1));
            else if (e.key === "ArrowUp") (e.preventDefault(), move(at - 1));
            else if (e.key === "Home") (e.preventDefault(), move(0));
            else if (e.key === "End") (e.preventDefault(), move(list.length - 1));
            else if (e.key === "Escape") (e.preventDefault(), closeAndFocus());
            else if (e.key === "Tab") setOpen(false);
          }}
        >
          {items.map((item, i) =>
            "separator" in item ? (
              <div key={`sep-${i}`} className="menu-separator" role="separator" />
            ) : (
              <button
                key={item.label}
                type="button"
                role={item.checked === undefined ? "menuitem" : "menuitemradio"}
                aria-checked={item.checked}
                className="menu-item"
                disabled={item.disabled}
                onClick={() => {
                  closeAndFocus();
                  item.onSelect();
                }}
              >
                <span>{item.label}</span>
                {item.shortcut && <kbd>{item.shortcut}</kbd>}
                {item.checked && (
                  <svg className="menu-check" viewBox="0 0 12 12" aria-hidden="true">
                    <path d="M2.5 6.5l2.5 2.5 4.5-5.5" />
                  </svg>
                )}
              </button>
            ),
          )}
        </div>
      )}
    </div>
  );
}
