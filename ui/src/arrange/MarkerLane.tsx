import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { Marker, MarkerColour } from "../bridge/protocol";
import { transport } from "../state/transport";
import { MARKER_COLOURS, sectionMoves } from "./markers";
import { beatAt, formatBars, snap, stepFrom, type Grid, type Step } from "./time";

type Props = {
  markers: Marker[];
  grid: Grid;
  pxPerSecond: number;
  step: Step;
  onSeek: (seconds: number) => void;
  onNotice: (message: string) => void;
};

const DRAG_PX = 3;

type Drag = { id: string; pointerId: number; x0: number; time: number; moved: boolean };

/**
 * The marker lane under the ruler (arranging step 3): named, coloured points along the song.
 * Double-click the lane to add one there (snapped to the grid) and name it; click a marker to
 * move the playhead to it; drag it to move it (Alt: without snapping); double-click it or press
 * Enter on it to rename it or pick its colour; Left/Right move it a grid step; Delete removes it.
 * M adds one at the playhead, and , and . jump to the previous and next one (App.tsx). Each edit
 * is one undo step; markers keep their beats when the tempo changes.
 */
export function MarkerLane({ markers, grid, pxPerSecond, step, onSeek, onNotice }: Props) {
  const [editing, setEditing] = useState<string | null>(null);
  const [drag, setDrag] = useState<Drag | null>(null);
  const ref = useRef<HTMLDivElement>(null);
  const flags = useRef(new Map<string, HTMLButtonElement>());
  const refocus = useRef<string | null>(null);

  // After an edit the flags re-render: keep the keyboard on the one being worked on.
  useEffect(() => {
    if (refocus.current === null) return;
    flags.current.get(refocus.current)?.focus();
    refocus.current = null;
  });

  // A marker added elsewhere (M, the + button) opens its name field (markerAdded below).
  useEffect(() => {
    const open = (e: Event) => setEditing((e as CustomEvent<string>).detail);
    window.addEventListener(ADDED_EVENT, open);
    return () => window.removeEventListener(ADDED_EVENT, open);
  }, []);

  const reply = (r: { ok: boolean; error?: string }) => {
    if (!r.ok) onNotice(r.error ?? t("The marker couldn't be changed."));
  };
  const timeAt = (clientX: number) => Math.max(0, (clientX - ref.current!.getBoundingClientRect().left) / pxPerSecond);
  const placeAt = (seconds: number, free: boolean) => Math.max(0, free ? seconds : snap(seconds, step));

  const move = (m: Marker, seconds: number) => {
    refocus.current = m.id;
    send({ type: "marker.move", id: m.id, beat: beatAt(grid, seconds) }).then(reply);
  };
  const remove = (index: number) => {
    const m = markers[index];
    refocus.current = (markers[index + 1] ?? markers[index - 1])?.id ?? null;
    send({ type: "marker.remove", id: m.id }).then(reply);
  };

  const edited = editing ? markers.find((m) => m.id === editing) : undefined;

  /** A section edit: everything from the marker to the next one, in one undo step. */
  const section = (m: Marker, action: SectionAction) => {
    const moves = sectionMoves(markers, markers.indexOf(m));
    if (action === "earlier" && moves.earlier === undefined) return;
    if (action === "later" && moves.later === undefined) return;
    send(
      action === "duplicate" ? { type: "section.duplicate", id: m.id }
      : action === "delete" ? { type: "section.delete", id: m.id }
      : { type: "section.move", id: m.id, before: action === "earlier" ? moves.earlier : moves.later },
    ).then((r) => {
      if (!r.ok) return onNotice(r.error);
      // The marker's id changes when its section moves: stay on the one with its name at its new place.
      if (action === "earlier" || action === "later") {
        const at = r.markers.find((x) => x.name === m.name && !markers.some((old) => old.id === x.id));
        if (at) refocus.current = at.id;
      } else if (action === "duplicate") refocus.current = m.id;
    });
  };

  return (
    <div
      ref={ref}
      className="marker-lane"
      role="group"
      aria-label={t("Markers. Double-click to add one.")}
      onDoubleClick={(e) => {
        if (e.target !== e.currentTarget) return;
        const seconds = placeAt(timeAt(e.clientX), e.altKey);
        send({ type: "marker.add", beat: beatAt(grid, seconds) }).then((r) => {
          if (!r.ok) return onNotice(r.error);
          setEditing(r.id);
        });
      }}
    >
      {markers.map((m, i) => {
        const dragged = drag?.id === m.id && drag.moved ? drag.time : null;
        const time = dragged ?? m.time;
        const next = markers[i + 1];
        // A name never runs over the next marker.
        const room = next && dragged === null ? Math.max(14, (next.time - m.time) * pxPerSecond - 2) : undefined;
        return (
          <button
            key={m.id}
            ref={(el) => {
              if (el) flags.current.set(m.id, el);
              else flags.current.delete(m.id);
            }}
            type="button"
            className="marker-flag"
            data-colour={m.colour || "default"}
            data-dragging={dragged !== null}
            data-marker-id={m.id}
            style={{ transform: `translateX(${time * pxPerSecond}px)`, maxWidth: room }}
            aria-label={t("Marker {name} at {position}", { name: m.name, position: formatBars(time, grid) })}
            title={`${m.name} · ${t("click: go there · drag to move (Alt: off the grid) · double-click or Enter: rename or colour · Delete removes it")}`}
            onPointerDown={(e) => {
              if (e.button !== 0) return;
              e.currentTarget.setPointerCapture(e.pointerId);
              setDrag({ id: m.id, pointerId: e.pointerId, x0: e.clientX, time: m.time, moved: false });
            }}
            onPointerMove={(e) => {
              if (!drag || drag.id !== m.id || drag.pointerId !== e.pointerId) return;
              const moved = drag.moved || Math.abs(e.clientX - drag.x0) >= DRAG_PX;
              if (!moved) return;
              // Where the flag's line goes: its start follows the pointer by the same offset it was grabbed at.
              setDrag({ ...drag, moved, time: placeAt(m.time + (e.clientX - drag.x0) / pxPerSecond, e.altKey) });
            }}
            onPointerUp={(e) => {
              if (!drag || drag.id !== m.id) return;
              setDrag(null);
              if (!drag.moved) return onSeek(m.time);
              const seconds = placeAt(m.time + (e.clientX - drag.x0) / pxPerSecond, e.altKey);
              if (Math.abs(seconds - m.time) > 1e-6) move(m, seconds);
            }}
            onPointerCancel={() => setDrag(null)}
            onDoubleClick={(e) => {
              e.stopPropagation();
              setEditing(m.id);
            }}
            onKeyDown={(e) => {
              if (e.key === "Enter") {
                e.preventDefault();
                e.stopPropagation();
                setEditing(m.id);
              } else if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "d") {
                e.preventDefault();
                e.stopPropagation();
                section(m, "duplicate");
              } else if (e.altKey && (e.key === "ArrowLeft" || e.key === "ArrowRight")) {
                e.preventDefault();
                e.stopPropagation();
                section(m, e.key === "ArrowLeft" ? "earlier" : "later");
              } else if (e.key === "ArrowLeft" || e.key === "ArrowRight") {
                e.preventDefault();
                e.stopPropagation();
                const seconds = Math.max(0, stepFrom(m.time, e.key === "ArrowRight" ? 1 : -1, step));
                if (Math.abs(seconds - m.time) > 1e-6) move(m, seconds);
              } else if (e.key === "Delete" || e.key === "Backspace") {
                e.preventDefault();
                e.stopPropagation();
                remove(i);
              }
            }}
          >
            <span className="marker-name">{m.name}</span>
          </button>
        );
      })}
      {edited && (
        <MarkerEditor
          key={edited.id}
          marker={edited}
          x={edited.time * pxPerSecond}
          onRename={(name) => {
            if (name.trim() && name.trim() !== edited.name) send({ type: "marker.set", id: edited.id, name: name.trim() }).then(reply);
          }}
          onColour={(colour) => send({ type: "marker.set", id: edited.id, colour }).then(reply)}
          moves={sectionMoves(markers, markers.indexOf(edited))}
          onSection={(action) => section(edited, action)}
          onClose={(focusFlag) => {
            if (focusFlag) refocus.current = edited.id;
            setEditing(null);
          }}
        />
      )}
    </div>
  );
}

type SectionAction = "duplicate" | "delete" | "earlier" | "later";

/** The name field on the lane, with the colours and the section's edits under it: Enter (or
    leaving it) renames, Escape cancels; a colour applies at once and keeps the field open; a
    section edit closes it. */
function MarkerEditor({ marker, x, moves, onRename, onColour, onSection, onClose }: {
  marker: Marker;
  x: number;
  moves: { earlier?: string; later?: string };
  onRename: (name: string) => void;
  onColour: (colour: MarkerColour) => void;
  onSection: (action: SectionAction) => void;
  onClose: (focusFlag: boolean) => void;
}) {
  const input = useRef<HTMLInputElement>(null);
  const done = useRef(false);
  useEffect(() => {
    input.current?.focus();
    input.current?.select();
  }, []);
  const finish = (rename: boolean, focusFlag: boolean) => {
    if (done.current) return;
    done.current = true;
    if (rename) onRename(input.current?.value ?? "");
    onClose(focusFlag);
  };
  return (
    <div className="marker-editor" style={{ transform: `translateX(${x}px)` }} onPointerDown={(e) => e.stopPropagation()} onDoubleClick={(e) => e.stopPropagation()}>
      <input
        ref={input}
        className="tempo-field marker-field"
        defaultValue={marker.name}
        maxLength={40}
        aria-label={t("Marker name ({name})", { name: marker.name })}
        onBlur={() => finish(true, false)}
        onKeyDown={(e) => {
          e.stopPropagation();
          if (e.key === "Enter") finish(true, true);
          else if (e.key === "Escape") finish(false, true);
        }}
      />
      <div className="marker-popover">
      <div className="marker-colours" role="radiogroup" aria-label={t("Marker colour")}>
        {MARKER_COLOURS.map((c) => (
          <button
            key={c.id || "default"}
            type="button"
            role="radio"
            aria-checked={marker.colour === c.id}
            aria-label={c.name}
            title={c.name}
            className="marker-swatch"
            data-colour={c.id || "default"}
            // Keeps the name field focused: a press would move focus here, blurring the field and
            // closing the editor before the click lands.
            onMouseDown={(e) => e.preventDefault()}
            onClick={() => onColour(c.id)}
          />
        ))}
      </div>
      <div className="marker-actions" role="group" aria-label={t("Section {name} (to the next marker)", { name: marker.name })}>
        {(
          [
            ["duplicate", t("Duplicate"), t("Copy this section right after itself (Ctrl+D on the marker)"), true],
            ["earlier", t("← Move"), t("Move this section before the previous one (Alt+← on the marker)"), moves.earlier !== undefined],
            ["later", t("Move →"), t("Move this section after the next one (Alt+→ on the marker)"), moves.later !== undefined],
            ["delete", t("Delete"), t("Delete this section: every track's clips, automation and tempo in it (Ctrl+Z undoes it)"), true],
          ] as const
        ).map(([action, label, title, enabled]) => (
          <button
            key={action}
            type="button"
            className="marker-action"
            data-action={action}
            title={title}
            disabled={!enabled}
            onMouseDown={(e) => e.preventDefault()}
            onClick={() => {
              finish(false, false);
              onSection(action);
            }}
          >
            {label}
          </button>
        ))}
      </div>
      </div>
    </div>
  );
}

const ADDED_EVENT = "label:marker-added";

/** Opens a new marker's name field on the lane (the lane listens for this). */
function markerAdded(id: string) {
  window.dispatchEvent(new CustomEvent(ADDED_EVENT, { detail: id }));
}

/** Adds a marker at the playhead (M, or the lane's + button), on the nearest beat, then opens its
    name field. */
export function addMarkerAtPlayhead(grid: Grid, onNotice: (message: string) => void) {
  const beat = Math.max(0, Math.round(beatAt(grid, transport.positionNow())));
  send({ type: "marker.add", beat }).then((r) => {
    if (!r.ok) return onNotice(r.error);
    markerAdded(r.id);
  });
}
