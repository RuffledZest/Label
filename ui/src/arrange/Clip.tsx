import { useEffect, useRef } from "react";
import type { ClipState } from "../bridge/protocol";
import { MIN_CLIP_LENGTH, TRACK_HEIGHT } from "./layout";
import { drawNotes } from "./notes";
import { drawPeaks, loadPeaks } from "./peaks";
import { FRAME_SECONDS, useVocalView } from "../vocal/view";

/** What a drag would do if released now. */
export type ClipEdit = {
  clipId: string;
  trackIndex: number;
  start: number;
  length: number;
  offset: number;
};

type Props = {
  clip: ClipState;
  trackIndex: number;
  trackCount: number;
  colour: string;
  pxPerSecond: number;
  /** For placing MIDI notes, which are stored in beats. */
  secondsPerBeat: number;
  /** A vocal clip: its notes show their lyrics. */
  vocal?: boolean;
  /** Vocal clips: the track's rendered view (pitch lines and waveform), drawn behind the notes. */
  vocalView?: string;
  selected: boolean;
  /** The in-progress drag for this clip, drawn instead of its saved position. */
  preview: ClipEdit | null;
  /** Visible content range in pixels; only that part of the waveform is drawn. */
  viewLeft: number;
  viewWidth: number;
  /** Snaps a moved clip's start: to the grid, or to a neighbouring clip's edge when close. */
  snapMove: (clipId: string, start: number, length: number, trackIndex: number, free: boolean) => number;
  /** Snaps a trimmed edge the same way. */
  snapEdge: (clipId: string, time: number, trackIndex: number, free: boolean) => number;
  /** Press on the clip. toggle: Ctrl/Shift-click. Returns false if no drag should follow. */
  onPress: (id: string, toggle: boolean) => boolean;
  /** A plain click (no drag) on a clip that was already selected: select it alone. */
  onClick: (id: string) => void;
  onPreview: (edit: ClipEdit | null, kind: "move" | "trim") => void;
  onCommit: (edit: ClipEdit, kind: "move" | "trim") => void;
  /** Double-click a MIDI clip to edit its notes. */
  onOpen?: (id: string) => void;
};

const EDGE_PX = 8;          // grab zone for trimming
const DRAG_THRESHOLD_PX = 3; // movement before a press becomes a drag

type Drag = {
  kind: "move" | "trim-start" | "trim-end";
  pointerX: number;
  pointerY: number;
  started: boolean;
  /** Pressed an already-selected clip: a click without a drag selects it alone. */
  narrowOnClick: boolean;
};

export function Clip(props: Props) {
  const { clip, trackIndex, colour, pxPerSecond, selected, preview, viewLeft, viewWidth } = props;
  const canvasRef = useRef<HTMLCanvasElement>(null);
  // MIDI clips have no audio file: no waveform, no source-length limit, never "missing".
  const audio = clip.kind === "audio" ? clip : null;
  const drag = useRef<Drag | null>(null);

  // Drag maths always uses the saved clip (`clip`); the preview is only drawn.
  const shown = preview ?? { start: clip.start, length: clip.length, offset: clip.offset, trackIndex };
  const left = shown.start * pxPerSecond;
  const width = Math.max(2, shown.length * pxPerSecond);
  const laneShift = (shown.trackIndex - trackIndex) * TRACK_HEIGHT;

  // Draw only the on-screen slice (plus a margin) of long clips: canvases have a size limit.
  const margin = 200;
  const visibleFrom = Math.max(0, viewLeft - margin - left);
  const visibleTo = Math.min(width, viewLeft + viewWidth + margin - left);
  const canvasWidth = Math.max(0, visibleTo - visibleFrom);

  useEffect(() => {
    if (!audio?.peaks.ready || canvasWidth <= 0) return;
    let cancelled = false;
    loadPeaks(audio.peaks.key).then((peaks) => {
      if (cancelled || !peaks || !canvasRef.current) return;
      const from = shown.offset + visibleFrom / pxPerSecond;
      const to = shown.offset + visibleTo / pxPerSecond;
      drawPeaks(canvasRef.current, peaks, from, to, "rgb(255 255 255 / 0.62)");
    });
    return () => {
      cancelled = true;
    };
  }, [audio?.peaks.key, audio?.peaks.ready, shown.offset, pxPerSecond, visibleFrom, visibleTo, canvasWidth]);

  // Vocal clips: what the voice sings here, as a waveform behind the notes (like an audio clip's).
  const voiceCanvas = useRef<HTMLCanvasElement>(null);
  const view = useVocalView(props.vocalView);
  useEffect(() => {
    const c = voiceCanvas.current;
    if (!c || !view || canvasWidth <= 0) return;
    const dpr = window.devicePixelRatio || 1;
    const w = Math.max(1, Math.round(c.clientWidth * dpr));
    const h = Math.max(1, Math.round(c.clientHeight * dpr));
    if (c.width !== w) c.width = w;
    if (c.height !== h) c.height = h;
    const ctx = c.getContext("2d");
    if (!ctx) return;
    ctx.clearRect(0, 0, w, h);
    // The audio belongs to the saved clip position, so a dragged clip carries its waveform along.
    const from = clip.start + visibleFrom / pxPerSecond;
    const to = clip.start + visibleTo / pxPerSecond;
    const framePx = Math.max(dpr, FRAME_SECONDS * pxPerSecond * dpr);
    ctx.fillStyle = "rgb(255 255 255 / 0.16)";
    for (const p of view) {
      for (let k = 0; k < p.frames; k++) {
        const t = p.start + k * FRAME_SECONDS;
        if (t < from || t > to) continue;
        const x = (t - from) * pxPerSecond * dpr;
        const lo = p.data[k * 4 + 2];
        const hi = p.data[k * 4 + 3];
        ctx.fillRect(x, h / 2 - hi * (h / 2), framePx, Math.max(dpr, (hi - lo) * (h / 2)));
      }
    }
  }, [view, clip.start, pxPerSecond, visibleFrom, visibleTo, canvasWidth]);

  // MIDI clips: a mini piano roll of their notes.
  const notes = clip.kind === "midi" ? clip.notes : null;
  useEffect(() => {
    if (!notes || canvasWidth <= 0 || !canvasRef.current) return;
    drawNotes(canvasRef.current, notes, {
      secondsPerBeat: props.secondsPerBeat,
      pxPerSecond,
      offset: shown.offset,
      fromPx: visibleFrom,
      lyrics: props.vocal,
    });
  }, [notes, props.secondsPerBeat, props.vocal, pxPerSecond, shown.offset, visibleFrom, visibleTo, canvasWidth]);

  const editFrom = (e: React.PointerEvent, d: Drag): ClipEdit => {
    const dx = (e.clientX - d.pointerX) / pxPerSecond;
    const free = e.altKey;
    const end = clip.start + clip.length;

    if (d.kind === "move") {
      // Moving by the pointer's delta keeps the grab point under the pointer; the start snaps.
      const lanes = Math.round((e.clientY - d.pointerY) / TRACK_HEIGHT);
      const trackIndexNow = Math.min(props.trackCount - 1, Math.max(0, trackIndex + lanes));
      const start = Math.max(0, props.snapMove(clip.id, clip.start + dx, clip.length, trackIndexNow, free));
      return { clipId: clip.id, trackIndex: trackIndexNow, start, length: clip.length, offset: clip.offset };
    }

    if (d.kind === "trim-end") {
      const maxEnd = audio ? clip.start + (audio.sourceLength - clip.offset) : Infinity;
      const newEnd = Math.min(maxEnd, Math.max(clip.start + MIN_CLIP_LENGTH, props.snapEdge(clip.id, end + dx, trackIndex, free)));
      return { clipId: clip.id, trackIndex, start: clip.start, length: newEnd - clip.start, offset: clip.offset };
    }

    // trim-start: the right edge stays put; the source slides under the clip.
    const minStart = Math.max(0, clip.start - clip.offset);
    const newStart = Math.min(end - MIN_CLIP_LENGTH, Math.max(minStart, props.snapEdge(clip.id, clip.start + dx, trackIndex, free)));
    const delta = newStart - clip.start;
    return { clipId: clip.id, trackIndex, start: newStart, length: clip.length - delta, offset: clip.offset + delta };
  };

  const kindAt = (e: React.PointerEvent): Drag["kind"] => {
    const x = e.clientX - (e.currentTarget as HTMLElement).getBoundingClientRect().left;
    if (width > EDGE_PX * 4) {
      if (x <= EDGE_PX) return "trim-start";
      if (x >= width - EDGE_PX) return "trim-end";
    }
    return "move";
  };

  return (
    <div
      className="clip"
      data-clip-id={clip.id}
      data-selected={selected}
      data-missing={audio?.missing ?? false}
      data-dragging={preview !== null}
      data-narrow={width <= EDGE_PX * 4}
      style={{ transform: `translate(${left}px, ${laneShift}px)`, width, "--clip-colour": colour } as React.CSSProperties}
      aria-label={`Clip ${clip.name}`}
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        e.stopPropagation();
        // Selection changes on press (instant feedback), not on release.
        const toggle = e.ctrlKey || e.metaKey || e.shiftKey;
        const wasSelected = selected;
        if (!props.onPress(clip.id, toggle)) return;
        e.currentTarget.setPointerCapture(e.pointerId);
        drag.current = {
          kind: kindAt(e),
          pointerX: e.clientX,
          pointerY: e.clientY,
          started: false,
          narrowOnClick: wasSelected && !toggle,
        };
      }}
      onPointerMove={(e) => {
        const d = drag.current;
        if (!d) {
          // Hover: show which edit a press would start.
          const k = kindAt(e);
          e.currentTarget.style.cursor = k === "move" ? "" : "ew-resize";
          return;
        }
        if (!d.started && Math.hypot(e.clientX - d.pointerX, e.clientY - d.pointerY) < DRAG_THRESHOLD_PX) return;
        d.started = true;
        props.onPreview(editFrom(e, d), d.kind === "move" ? "move" : "trim");
      }}
      onPointerUp={(e) => {
        const d = drag.current;
        drag.current = null;
        if (!d) return;
        if (!d.started) {
          if (d.narrowOnClick) props.onClick(clip.id);
          return;
        }
        const edit = editFrom(e, d);
        const kind = d.kind === "move" ? "move" : "trim";
        const changed =
          edit.start !== clip.start || edit.length !== clip.length || edit.offset !== clip.offset || edit.trackIndex !== trackIndex;
        if (changed) props.onCommit(edit, kind);
        else props.onPreview(null, kind);
      }}
      onDoubleClick={(e) => {
        e.stopPropagation();
        if (clip.kind === "midi") props.onOpen?.(clip.id);
      }}
      onPointerCancel={() => {
        drag.current = null;
        props.onPreview(null, "move");
      }}
    >
      {/* Grips that show where to drag to resize (the whole edge zone works). */}
      <span className="clip-grip" data-edge="start" aria-hidden="true" />
      <span className="clip-grip" data-edge="end" aria-hidden="true" />
      <div className="clip-name">{audio?.missing ? `${clip.name} (missing file)` : clip.name}</div>
      {canvasWidth > 0 && props.vocalView && (
        <canvas ref={voiceCanvas} className="clip-wave clip-voice" style={{ left: visibleFrom, width: canvasWidth }} aria-hidden="true" />
      )}
      {canvasWidth > 0 && (
        <canvas ref={canvasRef} className="clip-wave" style={{ left: visibleFrom, width: canvasWidth }} aria-hidden="true" />
      )}
    </div>
  );
}
