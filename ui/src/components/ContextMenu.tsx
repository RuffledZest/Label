import { useSyncExternalStore } from "react";
import { MenuList, type MenuAnchor, type MenuItem } from "./Menu";

/** The right-click menu that is open, if any: one at a time in the whole window. */
type Opened = { key: number; label: string; items: MenuItem[]; anchor: MenuAnchor; from: HTMLElement | null };

let opened: Opened | null = null;
let count = 0;
const listeners = new Set<() => void>();
const set = (next: Opened | null) => {
  opened = next;
  listeners.forEach((l) => l());
};

/**
 * Opens a menu where something was right-clicked, or beside it when the keyboard's menu key (or
 * Shift+F10) asked. A double-click can open one too, where it was. Text fields keep their own menu (cut, copy, paste), so nothing opens there.
 */
export function openContextMenu(e: React.MouseEvent<HTMLElement>, label: string, items: MenuItem[]) {
  if ((e.target as HTMLElement).closest('input:not([type="range"]), textarea')) return;
  e.preventDefault();
  e.stopPropagation();
  const focused = document.activeElement instanceof HTMLElement && document.activeElement !== document.body ? document.activeElement : null;
  // The menu key reports no mouse button (nor does Ctrl+click on a Mac, which is the mouse).
  const byKey = e.type === "contextmenu" && e.button !== 2 && !e.ctrlKey;
  const anchor = byKey ? visiblePart((e.target as HTMLElement).getBoundingClientRect()) : { left: e.clientX, right: e.clientX, top: e.clientY, bottom: e.clientY };
  set({ key: ++count, label, items, anchor, from: focused });
}

/** The part of a box inside the window: a clip or a track's lane can start far off to the left. */
function visiblePart(box: DOMRect): MenuAnchor {
  const x = (v: number) => Math.min(Math.max(v, 8), window.innerWidth - 8);
  const y = (v: number) => Math.min(Math.max(v, 8), window.innerHeight - 8);
  return { left: x(box.left), right: x(box.right), top: y(box.top), bottom: y(box.bottom) };
}

/** Draws the open right-click menu; once, at the window's root. */
export function ContextMenuHost() {
  const menu = useSyncExternalStore(
    (l) => {
      listeners.add(l);
      return () => listeners.delete(l);
    },
    () => opened,
  );
  if (!menu) return null;
  return (
    <MenuList
      key={menu.key}
      label={menu.label}
      items={menu.items}
      anchorOf={() => menu.anchor}
      gap={2}
      onClose={(refocus) => {
        // Not one opened since (a right-click elsewhere closes this and opens the next).
        if (opened === menu) set(null);
        if (refocus && menu.from?.isConnected) menu.from.focus();
      }}
    />
  );
}
