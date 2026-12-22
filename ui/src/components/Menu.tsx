import { useEffect, useId, useLayoutEffect, useRef, useState } from "react";
import { createPortal } from "react-dom";
import "./menu.css";

export type MenuItem =
  /** checked: one of a set of choices (a ✓ marks the current one). */
  /** swatch: a colour dot in front of the label (a track's colour choices). */
  | { label: string; shortcut?: string; disabled?: boolean; checked?: boolean; swatch?: string; onSelect: () => void }
  | { separator: true };

/**
 * A menu button with a dropdown list. Keyboard: Enter/Space/↓ opens, ↑↓ move,
 * Home/End jump, Enter selects, Escape closes and returns focus to the button.
 */
export function Menu({ label, items, buttonClassName = "menu-button", buttonContent, onOpen }: {
  label: string;
  items: MenuItem[];
  /** Style the trigger like another button (e.g. the "+ Track" button). */
  buttonClassName?: string;
  buttonContent?: React.ReactNode;
  /** Each time the list opens (to look up what it shows). */
  onOpen?: () => void;
}) {
  const [open, setOpen] = useState(false);
  // Near the right edge of the window, open leftward so the list stays on screen.
  const [alignRight, setAlignRight] = useState(false);
  // The list floats over the whole window (a portal, fixed in place beside its button), so no
  // scrolling area can clip it or paint over it. Near the bottom of the window (the mixer) it
  // opens upward, and it is never taller than the room on the side it opens to.
  const [placement, setPlacement] = useState<{ up: boolean; style: React.CSSProperties } | null>(null);
  const buttonRef = useRef<HTMLButtonElement>(null);
  const listRef = useRef<HTMLDivElement>(null);
  const id = useId();

  const entries = () => [...(listRef.current?.querySelectorAll<HTMLButtonElement>("[role^=menuitem]:not(:disabled)") ?? [])];

  useLayoutEffect(() => {
    if (!open) return setPlacement(null);
    const button = buttonRef.current!.getBoundingClientRect();
    const list = listRef.current!;
    const below = window.innerHeight - button.bottom - 12;
    const above = button.top - 12;
    const up = list.scrollHeight > below && above > below;
    setPlacement({
      up,
      style: {
        top: up ? "auto" : button.bottom + 4,
        bottom: up ? window.innerHeight - button.top + 4 : "auto",
        left: alignRight ? "auto" : button.left,
        right: alignRight ? window.innerWidth - button.right : "auto",
        // As tall as the room allows: the File menu outgrew a fixed 26rem and hid About below a scroll.
        maxHeight: `${Math.max(120, up ? above : below)}px`,
      },
    });
  }, [open, alignRight]);

  useEffect(() => {
    if (!open) return;
    onOpen?.();
    entries()[0]?.focus();
    const close = (e: PointerEvent) => {
      if (!listRef.current?.contains(e.target as Node) && !buttonRef.current?.contains(e.target as Node)) setOpen(false);
    };
    // The list stays where it opened: if its button moves (what it sits in scrolls) or the window
    // resizes, close it. Other scrolling (the arrange view paging along during playback) doesn't.
    const anchor = buttonRef.current!.getBoundingClientRect();
    const closeOnScroll = (e: Event) => {
      if (listRef.current?.contains(e.target as Node)) return;
      const now = buttonRef.current?.getBoundingClientRect();
      if (!now || Math.abs(now.left - anchor.left) > 1 || Math.abs(now.top - anchor.top) > 1) setOpen(false);
    };
    const closeNow = () => setOpen(false);
    window.addEventListener("pointerdown", close, true);
    window.addEventListener("scroll", closeOnScroll, true);
    window.addEventListener("resize", closeNow);
    return () => {
      window.removeEventListener("pointerdown", close, true);
      window.removeEventListener("scroll", closeOnScroll, true);
      window.removeEventListener("resize", closeNow);
    };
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

      {open && createPortal(
        <div
          ref={listRef}
          id={id}
          className="menu-list"
          data-align={alignRight ? "right" : "left"}
          data-up={placement?.up ?? false}
          style={placement?.style}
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
                key={`${i}:${item.label}`}
                type="button"
                role={item.checked === undefined ? "menuitem" : "menuitemradio"}
                aria-checked={item.checked}
                className="menu-item"
                disabled={item.disabled}
                onClick={(e) => {
                  // Chosen with the keyboard: focus goes back to the button, to carry on from
                  // there. With the mouse it goes nowhere, so Space plays the song again instead
                  // of reopening the menu (the button would take Space for itself).
                  if (e.detail > 0) setOpen(false);
                  else closeAndFocus();
                  item.onSelect();
                }}
              >
                <span className="menu-label">
                  {item.swatch && <span className="menu-swatch" style={{ background: item.swatch }} aria-hidden="true" />}
                  {item.label}
                </span>
                {item.shortcut && <kbd>{item.shortcut}</kbd>}
                {item.checked && (
                  <svg className="menu-check" viewBox="0 0 12 12" aria-hidden="true">
                    <path d="M2.5 6.5l2.5 2.5 4.5-5.5" />
                  </svg>
                )}
              </button>
            ),
          )}
        </div>,
        // Inside a modal dialog (an effect's editor) the list goes into the dialog: everything
        // outside an open modal <dialog> is inert, so clicks on it would do nothing.
        buttonRef.current?.closest("dialog") ?? document.body,
      )}
    </div>
  );
}
