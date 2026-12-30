import { type ReactNode, useEffect, useId, useLayoutEffect, useRef, useState } from "react";
import { createPortal } from "react-dom";
import "./menu.css";

export type MenuItem =
  /** checked: one of a set of choices (a ✓ marks the current one). */
  /** swatch: a colour dot in front of the label (a track's colour choices); picture: a small one (a voice's). */
  | { label: string; shortcut?: string; disabled?: boolean; checked?: boolean; swatch?: string; picture?: ReactNode; onSelect: () => void }
  /** pin: what follows stays in sight at the bottom while a long list above it scrolls. */
  | { separator: true; pin?: boolean };

/** What a menu's list opens beside: its button, or the point that was right-clicked. */
export type MenuAnchor = { left: number; right: number; top: number; bottom: number };

/**
 * A menu's floating list. Keyboard: ↑↓ move, Home/End jump, Enter selects, Escape closes.
 * It floats over the whole window (a portal, fixed in place), so no scrolling area can clip it or
 * paint over it. Near the bottom of the window (the mixer) it opens upward, near the right edge
 * leftward, and it is never taller than the room on the side it opens to.
 */
export function MenuList({ id, label, items, anchorOf, gap = 4, host, isTrigger, onClose }: {
  id?: string;
  label: string;
  items: MenuItem[];
  /** Where it opens; null once its button is gone. The list closes if this moves. */
  anchorOf: () => MenuAnchor | null;
  gap?: number;
  host?: Element;
  /** A press here doesn't count as one outside the list (its button closes it itself). */
  isTrigger?: (target: Node) => boolean;
  /** refocus: chosen or closed with the keyboard, so focus goes back to where it came from. */
  onClose: (refocus: boolean) => void;
}) {
  const listRef = useRef<HTMLDivElement>(null);
  const [placement, setPlacement] = useState<{ up: boolean; alignRight: boolean; style: React.CSSProperties } | null>(null);
  const latest = useRef({ anchorOf, isTrigger, onClose });
  latest.current = { anchorOf, isTrigger, onClose };

  const entries = () => [...(listRef.current?.querySelectorAll<HTMLButtonElement>("[role^=menuitem]:not(:disabled)") ?? [])];

  useLayoutEffect(() => {
    const anchor = latest.current.anchorOf();
    if (!anchor) return;
    const alignRight = anchor.left + 260 > window.innerWidth;
    const below = window.innerHeight - anchor.bottom - 12;
    const above = anchor.top - 12;
    const up = listRef.current!.scrollHeight > below && above > below;
    setPlacement({
      up,
      alignRight,
      style: {
        top: up ? "auto" : anchor.bottom + gap,
        bottom: up ? window.innerHeight - anchor.top + gap : "auto",
        left: alignRight ? "auto" : anchor.left,
        right: alignRight ? window.innerWidth - anchor.right : "auto",
        // As tall as the room allows: the File menu outgrew a fixed 26rem and hid About below a scroll.
        maxHeight: `${Math.max(120, up ? above : below)}px`,
      },
    });
  }, [gap]);

  useEffect(() => {
    entries()[0]?.focus();
    const close = (e: PointerEvent) => {
      const target = e.target as Node;
      if (!listRef.current?.contains(target) && !latest.current.isTrigger?.(target)) latest.current.onClose(false);
    };
    // The list stays where it opened: if its button moves (what it sits in scrolls) or the window
    // resizes, close it. Other scrolling (the arrange view paging along during playback) doesn't.
    const anchor = latest.current.anchorOf();
    const closeOnScroll = (e: Event) => {
      if (listRef.current?.contains(e.target as Node)) return;
      const now = latest.current.anchorOf();
      if (!now || !anchor || Math.abs(now.left - anchor.left) > 1 || Math.abs(now.top - anchor.top) > 1) latest.current.onClose(false);
    };
    const closeNow = () => latest.current.onClose(false);
    window.addEventListener("pointerdown", close, true);
    window.addEventListener("scroll", closeOnScroll, true);
    window.addEventListener("resize", closeNow);
    return () => {
      window.removeEventListener("pointerdown", close, true);
      window.removeEventListener("scroll", closeOnScroll, true);
      window.removeEventListener("resize", closeNow);
    };
  }, []);

  const pinned = items.findIndex((item) => "separator" in item && item.pin);
  const row = (item: MenuItem, i: number) =>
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
          onClose(e.detail === 0);
          item.onSelect();
        }}
      >
        <span className="menu-label">
          {item.swatch && <span className="menu-swatch" style={{ background: item.swatch }} aria-hidden="true" />}
          {item.picture}
          {item.label}
        </span>
        {item.shortcut && <kbd>{item.shortcut}</kbd>}
        {item.checked && (
          <svg className="menu-check" viewBox="0 0 12 12" aria-hidden="true">
            <path d="M2.5 6.5l2.5 2.5 4.5-5.5" />
          </svg>
        )}
      </button>
    );

  return createPortal(
    <div
      ref={listRef}
      id={id}
      className="menu-list"
      data-align={placement?.alignRight ? "right" : "left"}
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
        else if (e.key === "Escape") (e.preventDefault(), onClose(true));
        else if (e.key === "Tab") onClose(false);
      }}
    >
      {(pinned < 0 ? items : items.slice(0, pinned)).map(row)}
      {pinned >= 0 && (
        <div className="menu-pinned" role="none">
          {items.slice(pinned).map((item, i) => row(item, pinned + i))}
        </div>
      )}
    </div>,
    host ?? document.body,
  );
}

/**
 * A menu button with a dropdown list. Keyboard: Enter/Space/↓ opens (see MenuList for the rest),
 * Escape closes and returns focus to the button.
 */
export function Menu({ label, title, items, buttonClassName = "menu-button", buttonContent }: {
  label: string;
  /** The button's tooltip, for one that shows only a picture. */
  title?: string;
  items: MenuItem[];
  /** Style the trigger like another button (e.g. the "+ Track" button). */
  buttonClassName?: string;
  buttonContent?: React.ReactNode;
}) {
  const [open, setOpen] = useState(false);
  const buttonRef = useRef<HTMLButtonElement>(null);
  const id = useId();

  return (
    <div className="menu">
      <button
        ref={buttonRef}
        type="button"
        className={buttonClassName}
        title={title}
        aria-label={title && label}
        aria-haspopup="menu"
        aria-expanded={open}
        aria-controls={open ? id : undefined}
        data-open={open}
        onPointerDown={(e) => {
          // Open on press, like native menus.
          if (e.button !== 0) return;
          e.preventDefault();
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
        <MenuList
          id={id}
          label={label}
          items={items}
          anchorOf={() => buttonRef.current?.getBoundingClientRect() ?? null}
          isTrigger={(target) => !!buttonRef.current?.contains(target)}
          // Inside a modal dialog (an effect's editor) the list goes into the dialog: everything
          // outside an open modal <dialog> is inert, so clicks on it would do nothing.
          host={buttonRef.current?.closest("dialog") ?? undefined}
          onClose={(refocus) => {
            setOpen(false);
            if (refocus) buttonRef.current?.focus();
          }}
        />
      )}
    </div>
  );
}
