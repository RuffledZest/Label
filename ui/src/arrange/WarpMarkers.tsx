import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { AudioClipState, WarpMarker } from "../bridge/protocol";
import { moveLimits, movedPoints, ownTimeAtX, sourceAt, warpOffers, warpPoints, xOfOwnTime } from "./warp";

type Props = {
  clip: AudioClipState;
  /** The clip's drawn width in pixels. */
  width: number;
  pxPerSecond: number;
  /** A marker being dragged: its index and where it is now (the clip draws its waveform warped
   *  to match); null when none is. */
  dragging: { index: number; at: number } | null;
  onDrag: (drag: { index: number; at: number } | null) => void;
  onNotice?: (message: string) => void;
};

/**
 * An audio clip's warp markers (time and pitch step 5): a line through the clip at each, with a
 * handle on the bottom edge. Drag a handle to move where that moment of the file plays (the audio
 * on either side stretches to meet it; Alt: no snapping to 10 ms); arrow keys move it 10 ms
 * (Shift: 100 ms); double-click or Delete removes it. Double-click the waveform of a clip that
 * follows the tempo to add one (Clip).
 */
export function WarpMarkers({ clip, width, pxPerSecond, dragging, onDrag, onNotice }: Props) {
  const drag = useRef<{ index: number; startX: number; startAt: number; moved: boolean } | null>(null);
  if (clip.warp.length === 0) return null;

  const points = dragging ? movedPoints(warpPoints(clip), dragging.index, dragging.at) : warpPoints(clip);

  const report = (reply: { ok: boolean; error?: string }) => {
    if (!reply.ok && reply.error) onNotice?.(reply.error);
  };
  const move = (index: number, at: number) => send({ type: "clip.warp", id: clip.id, move: index, at }).then(report);
  const remove = (index: number) => send({ type: "clip.warp", id: clip.id, remove: index }).then(report);

  const atFromPointer = (e: React.PointerEvent, d: NonNullable<typeof drag.current>) => {
    const at = d.startAt + ((e.clientX - d.startX) / pxPerSecond) * clip.speed;
    const [lo, hi] = moveLimits(warpPoints(clip), d.index);
    const kept = Math.min(hi, Math.max(lo, at));
    return e.altKey ? kept : Math.min(hi, Math.max(lo, Math.round(kept * 100) / 100));
  };

  return (
    <>
      {clip.warp.map((marker: WarpMarker, index) => {
        const at = points[index + 1].at;
        const x = xOfOwnTime(clip, at, pxPerSecond);
        if (x < -4 || x > width + 4) return null;
        const label = t("Warp marker {number}", { number: index + 1 });
        const text = t("the file's {source} s plays at {at} s", { source: marker.source.toFixed(3), at: at.toFixed(3) });
        return (
          <span key={index} className="clip-warp" style={{ left: x }} data-dragging={dragging?.index === index}>
            <span className="clip-warp-line" aria-hidden="true" />
            <span
              className="clip-warp-handle"
              role="slider"
              tabIndex={0}
              aria-label={label}
              aria-valuemin={Math.round(moveLimits(warpPoints(clip), index)[0] * 1000)}
              aria-valuemax={Math.round(moveLimits(warpPoints(clip), index)[1] * 1000)}
              aria-valuenow={Math.round(at * 1000)}
              aria-valuetext={text}
              title={`${label}: ${text}. ${t("Drag to warp (Alt: no snapping); double-click or Delete removes it")}`}
              onKeyDown={(e) => {
                if (e.key === "Delete" || e.key === "Backspace") {
                  e.preventDefault();
                  e.stopPropagation();
                  void remove(index);
                  return;
                }
                const delta = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0;
                if (!delta) return;
                e.preventDefault();
                e.stopPropagation();
                void move(index, marker.at + delta * (e.shiftKey ? 0.1 : 0.01));
              }}
              onPointerDown={(e) => {
                if (e.button !== 0) return;
                e.stopPropagation();
                e.currentTarget.setPointerCapture(e.pointerId);
                drag.current = { index, startX: e.clientX, startAt: marker.at, moved: false };
              }}
              onPointerMove={(e) => {
                const d = drag.current;
                if (!d) return;
                d.moved = d.moved || Math.abs(e.clientX - d.startX) >= 2;
                if (d.moved) onDrag({ index: d.index, at: atFromPointer(e, d) });
              }}
              onPointerUp={(e) => {
                const d = drag.current;
                drag.current = null;
                if (!d?.moved) return onDrag(null);
                void move(d.index, atFromPointer(e, d)).finally(() => onDrag(null));
              }}
              onPointerCancel={() => {
                drag.current = null;
                onDrag(null);
              }}
              onDoubleClick={(e) => {
                e.stopPropagation();
                void remove(index);
              }}
            />
          </span>
        );
      })}
    </>
  );
}

/** The file's moment to pin when the waveform is double-clicked `x` pixels into the clip. */
export function sourceAtClipX(clip: AudioClipState, x: number, pxPerSecond: number) {
  return sourceAt(warpPoints(clip), ownTimeAtX(clip, x, pxPerSecond));
}

/** The hits found in each file (by its peaks key: one per file contents), asked for once. A
 *  failure isn't kept, so the next look asks again. */
const foundHits = new Map<string, Promise<number[] | null>>();

function hitsOf(clip: AudioClipState): Promise<number[] | null> {
  const key = clip.peaks.key;
  let entry = foundHits.get(key);
  if (!entry) {
    entry = send({ type: "clip.transients", id: clip.id }).then((r) => (r.ok ? r.times : null));
    entry.then((times) => times || foundHits.delete(key));
    foundHits.set(key, entry);
  }
  return entry;
}

/**
 * The hits found in a selected clip's audio (drum hits, note starts: the engine's daw/Transients),
 * offered as warp markers: a faint line and an outlined handle at each, where a marker's handle
 * would be. A click makes it a marker (one undo step). Shown on a clip that follows the tempo, as
 * markers are; the first look at a file takes a moment while its hits are found.
 */
export function WarpOffers({ clip, width, pxPerSecond, onNotice }: Pick<Props, "clip" | "width" | "pxPerSecond" | "onNotice">) {
  const [found, setFound] = useState<{ key: string; times: number[] } | null>(null);
  const key = clip.peaks.key;

  useEffect(() => {
    let current = true;
    void hitsOf(clip).then((times) => {
      if (current && times) setFound({ key, times });
    });
    return () => {
      current = false;
    };
    // The file's hits: asked again only for another file (clip is read for its id).
  }, [key]);

  if (!found || found.key !== key) return null;

  const add = (source: number) =>
    send({ type: "clip.warp", id: clip.id, add: source }).then((r) => {
      if (!r.ok && r.error) onNotice?.(r.error);
    });

  return (
    <>
      {warpOffers(clip, found.times, pxPerSecond, width).map(({ source, x }) => (
        <span key={source} className="clip-warp clip-warp-offer" style={{ left: x }}>
          <span className="clip-warp-line" aria-hidden="true" />
          <span
            className="clip-warp-offer-handle"
            aria-hidden="true"
            title={t("A hit at the file's {source} s: click to make it a warp marker", { source: source.toFixed(3) })}
            onPointerDown={(e) => {
              if (e.button !== 0) return;
              // Not a press on the clip (no selection change, no drag).
              e.stopPropagation();
            }}
            onClick={(e) => {
              e.stopPropagation();
              void add(source);
            }}
            onDoubleClick={(e) => e.stopPropagation()}
          />
        </span>
      ))}
    </>
  );
}
