import { useEffect } from "react";

const keptFromBrowser = new WeakSet<Event>();

/** Whether a key press is only marked as handled to keep it from the browser: Label's own shortcuts
    may still act on it (Ctrl+= is one, and the user can put a command on any of them). */
export const onlyKeptFromBrowser = (e: KeyboardEvent) => keptFromBrowser.has(e);

/**
 * The UI runs in a browser engine, but it is a desktop app: switch off browser
 * behaviours that would break it (page zoom, reload, print, find, the browser's
 * context menu, and navigating away when a file is dropped outside a drop zone).
 */
export function useDesktopBehaviour() {
  useEffect(() => {
    const blockKeys = (e: KeyboardEvent) => {
      const ctrl = e.ctrlKey || e.metaKey;
      const key = e.key.toLowerCase();
      if (e.defaultPrevented) return;
      if (e.key === "F5" || e.key === "F3" || (ctrl && ["r", "p", "f", "g", "=", "+", "-", "0", "u"].includes(key))) {
        e.preventDefault();
        keptFromBrowser.add(e);
      }
    };
    const blockZoom = (e: WheelEvent) => {
      if (e.ctrlKey) e.preventDefault();
    };
    const blockMenu = (e: MouseEvent) => {
      if (!(e.target as HTMLElement).closest("input, textarea")) e.preventDefault();
    };
    // Drop zones handle (and preventDefault) their own drags first; everywhere else says "no".
    const blockFileNavigation = (e: DragEvent) => {
      if (e.defaultPrevented) return;
      e.preventDefault();
      if (e.dataTransfer) e.dataTransfer.dropEffect = "none";
    };

    window.addEventListener("keydown", blockKeys);
    window.addEventListener("wheel", blockZoom, { passive: false });
    window.addEventListener("contextmenu", blockMenu);
    window.addEventListener("dragover", blockFileNavigation);
    window.addEventListener("drop", blockFileNavigation);
    return () => {
      window.removeEventListener("keydown", blockKeys);
      window.removeEventListener("wheel", blockZoom);
      window.removeEventListener("contextmenu", blockMenu);
      window.removeEventListener("dragover", blockFileNavigation);
      window.removeEventListener("drop", blockFileNavigation);
    };
  }, []);
}
