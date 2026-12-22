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
 * Shift+F10) asked. Text fields keep their own menu (cut, copy, paste), so nothing opens there.
 */
export function openContextMenu(e: React.MouseEvent<HTMLElement>, label: string, items: MenuItem[]) {
  if ((e.target as HTMLElement).closest("input, textarea")) return;
  e.preventDefault();
  e.stopPropagation();
  const focused = document.activeElement instanceof HTMLElement && document.activeElement !== document.body ? document.activeElement : null;
  // The menu key reports no mouse button.
  const byKey = e.button !== 2;
  const box = byKey ? (e.target as HTMLElement).getBoundingClientRect() : null;
  const anchor = box ?? { left: e.clientX, right: e.clientX, top: e.clientY, bottom: e.clientY };
  set({ key: ++count, label, items, anchor, from: focused });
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
