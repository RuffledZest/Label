import { useCallback, useEffect, useRef, useState } from "react";
import { isConnected, send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { clampSize, isSide, limitsOf, readSizes, showSize, sizeAt, type Panel, type PanelSizes } from "../state/panelSizes";
import "./panelEdge.css";

/** The panels' sizes, and what changes one (null: back to its usual size). */
export function usePanelSizes() {
  const [sizes, setSizes] = useState<PanelSizes>({});
  const now = useRef(sizes);
  useEffect(() => {
    if (!isConnected()) return;
    void send({ type: "ui.getPanels" }).then((reply) => {
      if (!reply.ok) return;
      now.current = { ...readSizes(reply.sizes), ...now.current };
      setSizes(now.current);
    });
  }, []);
  const change = useCallback((panel: Panel, size: number | null) => {
    const { [panel]: _, ...rest } = now.current;
    now.current = size === null ? rest : { ...rest, [panel]: size };
    setSizes(now.current);
    void send({ type: "ui.setPanels", sizes: now.current });
  }, []);
  return { sizes, change };
}

/**
 * The edge of an open panel (a child of the shell, in the panel's place): drag it to make the
 * panel larger or smaller, double-click for its usual size, or use the arrow keys. While dragging,
 * only the shell's style changes, so nothing is drawn by React until the edge is let go.
 */
export function PanelEdge({ panel, label, onChange }: { panel: Panel; label: string; onChange: (panel: Panel, size: number | null) => void }) {
  const edge = useRef<HTMLDivElement>(null);
  const drag = useRef<{ pointer: number; grab: number; size: number | null } | null>(null);
  const side = isSide(panel);

  /** The edge's own place, and where the panel ends on its other side. */
  const places = () => {
    const box = edge.current!.getBoundingClientRect();
    const shell = edge.current!.parentElement!;
    const other = panel === "browser" ? shell.getBoundingClientRect().left : panel === "assistant" ? shell.getBoundingClientRect().right : shell.querySelector(".status-bar")!.getBoundingClientRect().top;
    return { at: side ? box.left + box.width / 2 : box.top + box.height / 2, other };
  };
  const sizeFor = (at: number) => sizeAt(panel, at, places().other, window.innerHeight);

  const finish = (e: React.PointerEvent) => {
    const d = drag.current;
    if (d?.pointer !== e.pointerId) return;
    drag.current = null;
    delete edge.current!.dataset.dragging;
    if (d.size !== null) onChange(panel, d.size);
  };

  const [least, most] = limitsOf(panel);
  return (
    <div
      ref={edge}
      className="panel-edge"
      data-panel={panel}
      data-side={side}
      role="separator"
      tabIndex={0}
      aria-label={label}
      aria-orientation={side ? "vertical" : "horizontal"}
      aria-valuemin={least}
      aria-valuemax={most}
      title={t("Drag to resize · double-click for the usual size")}
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        e.preventDefault();
        e.currentTarget.setPointerCapture(e.pointerId);
        drag.current = { pointer: e.pointerId, grab: (side ? e.clientX : e.clientY) - places().at, size: null };
        e.currentTarget.dataset.dragging = "true";
      }}
      onPointerMove={(e) => {
        const d = drag.current;
        if (d?.pointer !== e.pointerId) return;
        const size = sizeFor((side ? e.clientX : e.clientY) - d.grab);
        d.size = size;
        showSize(e.currentTarget.parentElement!, panel, size);
      }}
      onPointerUp={finish}
      onPointerCancel={finish}
      onDoubleClick={(e) => {
        showSize(e.currentTarget.parentElement!, panel, null);
        onChange(panel, null);
      }}
      onKeyDown={(e) => {
        const step = side ? { ArrowLeft: -16, ArrowRight: 16 }[e.key] : { ArrowUp: -16, ArrowDown: 16 }[e.key];
        if (!step) return;
        e.preventDefault();
        e.stopPropagation();
        onChange(panel, clampSize(panel, sizeFor(places().at + step)));
      }}
    />
  );
}
