import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { EffectType, KnownPlugin, PluginState, ProjectState, TrackState } from "../bridge/protocol";
import { BROWSER_DRAG, draggedItem, type BrowserItem } from "../browser/items";
import { Menu } from "../components/Menu";
import { HelpButton } from "../help/HelpButton";
import { t } from "../i18n/i18n";
import { EffectControls } from "../mixer/EffectControls";
import { PresetBar } from "../mixer/PresetBar";
import { onePerPlugin, pluginMenuName } from "../settings/pluginName";
import { effectDropTarget, type EffectDrop } from "./effectDrop";
import "./effects.css";

type Props = {
  project: ProjectState;
  /** The current track, whose chain is shown. */
  track: TrackState | undefined;
  effects: EffectType[];
  /** Third-party effects. */
  plugins: KnownPlugin[];
  /** An effect dropped here from the browser. */
  onDropItem: (item: BrowserItem) => void;
  onClose: () => void;
  onNotice: (message: string) => void;
};

/** Cards folded to their title, by effect. Kept while Label runs, so closing the panel or choosing
    another track doesn't open them again. */
const foldedCards = new Set<string>();

/** The current track's instrument and effects side by side, in the order the sound passes them. */
export function EffectsPanel({ project, track, effects, plugins, onDropItem, onClose, onNotice }: Props) {
  const slots = track && track.kind !== "folder" ? track.plugins : [];
  const report = (r: { ok: boolean; error?: string }) => void (!r.ok && r.error && onNotice(r.error));
  const [, redraw] = useState(0);
  const chain = useRef<HTMLDivElement>(null);
  const [drop, setDrop] = useState<(EffectDrop & { copy: boolean }) | null>(null);
  const [adding, setAdding] = useState(false);
  const dragEndedAt = useRef(0);
  const cancelDrag = useRef<(() => void) | null>(null);
  // Closing the panel, or another track being chosen, mid-drag drops nothing.
  useEffect(() => () => cancelDrag.current?.(), [track?.id]);

  // An effect moved with the keyboard keeps it: the browser drops focus from an element that moves.
  const order = slots.map((p) => p.id).join(",");
  const refocus = useRef<{ id: string; order: string } | null>(null);
  useLayoutEffect(() => {
    if (!refocus.current || refocus.current.order === order) return;
    const id = refocus.current.id;
    refocus.current = null;
    chain.current?.querySelector<HTMLElement>(`[data-plugin="${id}"] .effect-card-name`)?.focus();
  }, [order]);

  // One added is shown: with a wide instrument first, it would land out of sight.
  const seen = useRef({ track: track?.id, order });
  useEffect(() => {
    const before = seen.current;
    seen.current = { track: track?.id, order };
    if (before.track !== track?.id) return;
    const had = new Set(before.order.split(","));
    const added = order.split(",").filter((id) => id && !had.has(id));
    if (added.length === 1) chain.current?.querySelector(`[data-plugin="${added[0]}"]`)?.scrollIntoView({ block: "nearest", inline: "center" });
  }, [track?.id, order]);

  const startDrag = (e: React.PointerEvent, p: PluginState) => {
    if (e.button !== 0 || p.instrument || p.midi || !track) return;
    const { pointerId, clientX: startX, clientY: startY } = e;
    let target: EffectDrop | null = null;
    let active = false;
    const finish = () => {
      cancelDrag.current = null;
      window.removeEventListener("pointermove", onMove);
      window.removeEventListener("pointerup", onUp);
      window.removeEventListener("pointercancel", finish);
      window.removeEventListener("keydown", onKey, true);
      window.removeEventListener("blur", finish);
      if (active) dragEndedAt.current = performance.now();
      setDrop(null);
    };
    const onMove = (ev: PointerEvent) => {
      if (ev.pointerId !== pointerId) return;
      if (ev.buttons === 0) return finish(); // released where this window didn't hear it
      if (!active && Math.hypot(ev.clientX - startX, ev.clientY - startY) < 5) return;
      active = true;
      const box = chain.current!.getBoundingClientRect();
      const inside = ev.clientY >= box.top - 40 && ev.clientY <= box.bottom && ev.clientX >= box.left && ev.clientX <= box.right;
      const cards = [...chain.current!.querySelectorAll<HTMLElement>("[data-plugin]")].map((el) => {
        const r = el.getBoundingClientRect();
        return { id: el.dataset.plugin!, left: r.left, right: r.right, instrument: el.dataset.instrument === "true" };
      });
      target = inside ? effectDropTarget(cards, ev.clientX, p.id) : null;
      // The line is drawn inside the scrolling chain, so it stays with the cards.
      setDrop(target && { ...target, lineX: target.lineX - box.left + chain.current!.scrollLeft, copy: ev.altKey });
    };
    const onUp = (ev: PointerEvent) => {
      if (ev.pointerId !== pointerId) return;
      finish();
      if (!active || !target || (target.unchanged && !ev.altKey)) return;
      send({ type: "plugin.move", id: p.id, target: track.id, index: target.index, copy: ev.altKey }).then(report);
    };
    const onKey = (ev: KeyboardEvent) => {
      if (ev.key !== "Escape" || !active) return;
      ev.preventDefault();
      ev.stopPropagation();
      finish();
    };
    cancelDrag.current = finish;
    window.addEventListener("pointermove", onMove);
    window.addEventListener("pointerup", onUp);
    window.addEventListener("pointercancel", finish);
    window.addEventListener("keydown", onKey, true);
    window.addEventListener("blur", finish);
  };

  const moveBy = (p: PluginState, step: number) => {
    const index = slots.indexOf(p) + step;
    if (!track || p.instrument || p.midi || index < 0 || index >= slots.length) return;
    refocus.current = { id: p.id, order };
    send({ type: "plugin.move", id: p.id, target: track.id, index }).then((r) => {
      if (!r.ok) refocus.current = null;
      report(r);
    });
  };

  const toggleFold = (id: string) => {
    if (!foldedCards.delete(id)) foldedCards.add(id);
    redraw((n) => n + 1);
  };

  const droppable = (e: React.DragEvent) => !!track && !track.frozen && e.dataTransfer.types.includes(BROWSER_DRAG) && draggedItem()?.type === "effect";

  return (
    <section className="effects-panel" aria-label={track ? t("Effects of {track}", { track: track.name }) : t("Effects")}
      style={track && ({ "--track-colour": track.colour } as React.CSSProperties)}>
      <header className="effects-panel-bar">
        <h2 className="effects-panel-title">{track ? t("Effects of {track}", { track: track.name }) : t("Effects")}</h2>
        <span className="mixer-hint">
          {track?.frozen ? t("Frozen: unfreeze the track to change its effects") : slots.length > 0 && t("The sound passes from left to right · drag a title to reorder (Alt: copy)")}
        </span>
        <HelpButton topic="effects" />
        <button type="button" className="icon-button" aria-label={t("Close the effects panel")} title={t("Close")} onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
      </header>
      {!track || track.kind === "folder" ? (
        <p className="effects-empty">{t("Select a track to see its effects.")}</p>
      ) : (
        <div
          className="effects-chain"
          ref={chain}
          inert={!!track.frozen}
          data-frozen={!!track.frozen}
          data-adding={adding}
          onDragOver={(e) => {
            if (!droppable(e)) return;
            e.preventDefault();
            e.dataTransfer.dropEffect = "copy";
            setAdding(true);
          }}
          onDragLeave={(e) => !e.currentTarget.contains(e.relatedTarget as Node) && setAdding(false)}
          onDrop={(e) => {
            setAdding(false);
            const item = draggedItem();
            if (!droppable(e) || !item) return;
            e.preventDefault();
            onDropItem(item);
          }}
        >
          {slots.map((p) => {
            const folded = foldedCards.has(p.id);
            return (
              <article key={p.id} className="effect-card" aria-label={p.name} data-plugin={p.id} data-instrument={!!p.instrument || !!p.midi}
                data-folded={folded} data-bypassed={!p.enabled} data-crashed={!!p.crashed}>
                <div className="effect-card-bar" data-movable={(!p.instrument && !p.midi) || undefined}
                  onPointerDown={(e) => !(e.target as HTMLElement).closest(".insert-power, .insert-more") && startDrag(e, p)}>
                  <button type="button" className="insert-power" aria-pressed={p.enabled}
                    aria-label={p.enabled ? t("Bypass {name}", { name: p.name }) : t("Turn on {name}", { name: p.name })}
                    title={p.enabled ? t("Bypass") : t("Turn on")}
                    onClick={() => send({ type: "plugin.setEnabled", id: p.id, on: !p.enabled }).then(report)} />
                  <button type="button" className="effect-card-name" aria-expanded={!folded}
                    title={folded ? t("Show {name}'s controls", { name: p.name }) : t("Fold {name} to its title", { name: p.name })}
                    onClick={() => performance.now() - dragEndedAt.current > 300 && toggleFold(p.id)}
                    onKeyDown={(e) => {
                      if (!e.altKey || (e.key !== "ArrowLeft" && e.key !== "ArrowRight")) return;
                      e.preventDefault();
                      e.stopPropagation();
                      moveBy(p, e.key === "ArrowLeft" ? -1 : 1);
                    }}>
                    {p.name}
                  </button>
                  <Menu label={t("{name} options", { name: p.name })} buttonClassName="insert-remove insert-more" buttonContent="⋯"
                    items={[
                      ...(p.external && !p.crashed && !p.absent ? [{ label: t("Open Window"), onSelect: () => void send({ type: "plugin.openEditor", id: p.id }).then(report) }] : []),
                      ...(p.crashed ? [{ label: t("Reload"), onSelect: () => void send({ type: "plugin.reload", id: p.id }).then(report) }] : []),
                      { label: t("Remove"), onSelect: () => void send({ type: "plugin.remove", id: p.id }).then(report) },
                    ]} />
                </div>
                {!folded && (
                  <div className="effect-card-body">
                    {p.crashed ? (
                      <div className="effect-card-own">
                        <p>{t("{name} crashed. The rest of the song still plays.", { name: p.name })}</p>
                        <button type="button" onClick={() => send({ type: "plugin.reload", id: p.id }).then(report)}>{t("Reload")}</button>
                      </div>
                    ) : p.absent ? (
                      <div className="effect-card-own">
                        <p>{t("{name} isn't available on this computer. Its settings are kept with the song.", { name: p.name })}</p>
                      </div>
                    ) : (
                      <>
                        <PresetBar plugin={p} onNotice={onNotice} />
                        <EffectControls plugin={p} tracks={project.tracks} songKey={project.key} onNotice={onNotice} />
                        {p.external && (
                          <div className="effect-card-own">
                            <p>{t("Its controls are in its own window.")}</p>
                            <button type="button" onClick={() => send({ type: "plugin.openEditor", id: p.id }).then(report)}>{t("Open Window")}</button>
                          </div>
                        )}
                      </>
                    )}
                  </div>
                )}
              </article>
            );
          })}
          <div className="effects-add">
            <Menu label={t("Add effect")} buttonClassName="insert-add" buttonContent={t("+ Effect")}
              items={[
                ...effects.filter((e) => !e.midi || track.kind === "instrument").map((e) => ({ label: e.name, onSelect: () => void send({ type: "plugin.add", target: track.id, effect: e.id }).then(report) })),
                ...(plugins.length ? [{ separator: true as const }] : []),
                ...onePerPlugin(plugins).map((p, _, listed) => ({
                  label: pluginMenuName(p, listed),
                  onSelect: () => void send({ type: "plugin.add", target: track.id, plugin: p.id }).then(report),
                })),
              ]} />
            {slots.every((p) => p.instrument || p.midi) && <p>{t("No effects yet. Add one here, or drag one in from the browser (B).")}</p>}
          </div>
          {drop && !(drop.unchanged && !drop.copy) && <div className="effects-drop-line" data-copy={drop.copy || undefined} style={{ left: drop.lineX }} />}
        </div>
      )}
    </section>
  );
}
