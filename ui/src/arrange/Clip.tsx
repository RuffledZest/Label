import { memo, useEffect, useRef, useState } from "react";
import type { AudioClipState, ClipLoop, ClipState } from "../bridge/protocol";
import { inkOn } from "./ink";
import { MIN_CLIP_LENGTH, trackIndexAt } from "./layout";
import { drawNotes } from "./notes";
import { canRepeat, passesIn, phaseIn, repeatedNotes } from "./repeats";
import { clipBeats, type Grid } from "./time";
import { drawPeaks, drawPeaksSpan, loadPeaks, prepareCanvas } from "./peaks";
import { SilentPhrases } from "../vocal/SilentPhrases";
import { sungName } from "../vocal/voices";
import { FRAME_SECONDS, useVocalView } from "../vocal/view";
import { ClipAudioTools } from "./ClipAudioTools";
import { ClipTakes } from "./ClipTakes";
import { sameClip, visibleSlice } from "./clipView";
import { sourceAtClipX, WarpMarkers, WarpOffers } from "./WarpMarkers";
import { movedPoints, warpPoints, warpSpans } from "./warp";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { MenuItem } from "../components/Menu";
import { openContextMenu } from "../components/ContextMenu";
import { RenameField } from "./RenameField";

/** A waveform on its clip's colour. */
const WAVE = "rgb(255 255 255 / 0.8)";

/** What a drag would do if released now. */
export type ClipEdit = {
  clipId: string;
  trackIndex: number;
  start: number;
  length: number;
  offset: number;
  /** A stretch (Ctrl+drag an audio clip's edge): the speed it would play its file at. */
  speed?: number;
  /** The clip repeats this part, which it didn't before (its end dragged by the top). */
  loop?: Pick<ClipLoop, "start" | "length">;
};

type Props = {
  clip: ClipState;
  trackIndex: number;
  /** Where each track's row starts (rows grow when automation lanes open under them). */
  trackTops: number[];
  /** A row's height without its lanes. Its pictures are drawn to it, so Arrange makes the clip anew when it changes. */
  trackHeight: number;
  colour: string;
  pxPerSecond: number;
  /** The song's tempo map, for placing MIDI notes (stored in beats). */
  grid: Grid;
  /** A vocal clip: its notes show their lyrics. */
  vocal?: boolean;
  /** Vocal clips: the track's rendered view (pitch lines and waveform), drawn behind the notes. */
  vocalView?: string;
  /** …and its phrases with nothing to play yet (VocalState.silent). */
  silent?: number[];
  selected: boolean;
  /** The in-progress drag for this clip, drawn instead of its saved position. */
  preview: ClipEdit | null;
  /** Visible content range in pixels; only that part of the waveform is drawn. */
  viewLeft: number;
  viewWidth: number;
  /** Its row is in sight: else its waveform and notes aren't drawn. */
  rowInSight: boolean;
  /** The language its texts are in: another one draws it again. */
  language: string;
  /** Snaps a moved clip's start: to the grid, or to a neighbouring clip's edge when close. */
  snapMove: (clipId: string, start: number, length: number, trackIndex: number, free: boolean) => number;
  /** Snaps a trimmed edge the same way. */
  snapEdge: (clipId: string, time: number, trackIndex: number, free: boolean) => number;
  /** Press on the clip. toggle: Ctrl/Shift-click. Returns false if no drag should follow. */
  onPress: (id: string, toggle: boolean) => boolean;
  /** A plain click (no drag) on a clip that was already selected: select it alone. */
  onClick: (id: string) => void;
  onPreview: (edit: ClipEdit | null, kind: DragKind) => void;
  onCommit: (edit: ClipEdit, kind: DragKind) => void;
  /** Double-click a MIDI clip to edit its notes, a take folder to comp its takes. */
  onOpen?: (id: string) => void;
  /** A message for the status line (an audio clip's menu: Normalize's result, or why it failed). */
  onNotice?: (message: string) => void;
  /** The right-click menu's items for the selection, `own` being this clip's. */
  menuItems?: (id: string, own: { rename: () => void; tools: MenuItem[] }) => MenuItem[];
};

/** What a drag does: move the clip, trim an edge, slip its content inside it (Ctrl+Alt), or stretch
 *  an audio clip by an edge (Ctrl). */
export type DragKind = "move" | "trim" | "slip" | "stretch";

/** A press, move or double-click inside one of the clip's dialogs (Clip Tempo…, Pitch and Speed…):
 *  React passes it up to the clip, its parent in React's tree, though it isn't on the clip. */
const fromDialog = (e: React.SyntheticEvent) => e.target instanceof Element && e.target.closest("dialog") !== null;

const EDGE_PX = 8;          // grab zone for trimming
const REPEAT_ZONE_PX = 23;   // the top of the end edge, above the trim grip: dragging it out repeats the clip
const DRAG_THRESHOLD_PX = 3; // movement before a press becomes a drag

type Drag = {
  kind: "move" | "trim-start" | "trim-end" | "repeat" | "slip" | "stretch-start" | "stretch-end";
  pointerX: number;
  pointerY: number;
  started: boolean;
  /** Pressed an already-selected clip: a click without a drag selects it alone. */
  narrowOnClick: boolean;
  /** Ctrl at an edge: a drag stretches (and selects the clip); a click toggles it, as Ctrl+click does. */
  stretchPress?: boolean;
};

/** Drawn again only when something it shows changed (sameClip): scrolling a big song or dragging one
    clip leaves the others alone. Its handlers must not change what it draws (useSteady). */
export const Clip = memo(ClipBody, sameClip);

function ClipBody(props: Props) {
  const { clip, trackIndex, colour, pxPerSecond, selected, preview, viewLeft, viewWidth } = props;
  const label =
    clip.kind === "takes"
      ? t("Take folder {name}, {count} takes (double-click to comp)", { name: clip.name, count: clip.takes.length })
      : clip.kind === "midi" && clip.takes
        ? t("Clip {name}, take {take} of {count}", { name: clip.name, take: clip.takes.current + 1, count: clip.takes.count })
        : t(clip.muted ? "Clip {name}, muted" : "Clip {name}", { name: clip.name });
  const canvasRef = useRef<HTMLCanvasElement>(null);
  // MIDI clips have no audio file: no waveform, no source-length limit, never "missing".
  const audio = clip.kind === "audio" ? clip : null;
  // Take folders trim like audio, as far as their takes reach.
  const sourced = clip.kind === "audio" || clip.kind === "takes" ? clip : null;
  const folder = clip.kind === "takes" ? clip : null;
  // A loop-recorded MIDI clip: its takes (one of them plays).
  const midiTakes = clip.kind === "midi" && clip.takes ? { ...clip, takes: clip.takes } : null;
  const drag = useRef<Drag | null>(null);
  const [renaming, setRenaming] = useState(false);
  // An audio clip's own menu items (Normalize, Reverse…), kept here by ClipAudioTools.
  const tools = useRef<MenuItem[]>([]);
  // A warp marker being dragged (the waveform follows it).
  const [warpDrag, setWarpDrag] = useState<{ index: number; at: number } | null>(null);

  // Drag maths always uses the saved clip (`clip`); the preview is only drawn.
  const shown: Omit<ClipEdit, "clipId"> = preview ?? { start: clip.start, length: clip.length, offset: clip.offset, trackIndex };
  const left = shown.start * pxPerSecond;
  const width = Math.max(2, shown.length * pxPerSecond);
  const laneShift = (props.trackTops[shown.trackIndex] ?? 0) - (props.trackTops[trackIndex] ?? 0);

  const repeats = canRepeat(clip, !!props.vocal) && !clip.loop;
  const loop = preview?.loop ?? clip.loop ?? null;

  const { from: visibleFrom, to: visibleTo } = visibleSlice(left, width, viewLeft, viewWidth);
  const canvasWidth = props.rowInSight ? Math.max(0, visibleTo - visibleFrom) : 0;

  const warpKey = audio ? JSON.stringify(audio.warp) : "";
  useEffect(() => {
    if (!audio?.peaks.ready || canvasWidth <= 0) return;
    let cancelled = false;
    loadPeaks(audio.peaks.key).then((peaks) => {
      if (cancelled || !peaks || !canvasRef.current) return;
      // In the file's seconds: a clip that follows the tempo, or has a speed of its own, plays its
      // file faster or slower (a stretch being dragged shows the speed it would have).
      const speed = shown.speed ?? audio.speed ?? 1;
      const from = (shown.offset + visibleFrom / pxPerSecond) * speed;
      const to = (shown.offset + visibleTo / pxPerSecond) * speed;
      const scale = Math.pow(10, (audio.gainDb ?? 0) / 20);
      // A reversed clip plays its file backwards from the end: draw that stretch, mirrored (CSS).
      if (loop) {
        // Each pass, from the clip's own time (a reversed clip's canvas is mirrored, so its passes
        // are placed from the right).
        const g = prepareCanvas(canvasRef.current);
        if (!g) return;
        const dpr = window.devicePixelRatio || 1;
        const phase = phaseIn(loop.length, shown.offset);
        const x = (time: number) => (time * pxPerSecond - visibleFrom) * dpr;
        for (const at of passesIn(loop.length, phase + visibleFrom / pxPerSecond, phase + visibleTo / pxPerSecond)) {
          const a = Math.max(0, at - phase), b = Math.min(shown.length, at - phase + loop.length);
          const s0 = (loop.start + phase + a - at) * speed, s1 = (loop.start + phase + b - at) * speed;
          const tone = at === 0 ? WAVE : "rgb(255 255 255 / 0.5)";
          if (audio.reversed) drawPeaksSpan(g, peaks, audio.sourceLength - s1, audio.sourceLength - s0, g.canvas.width - x(b), g.canvas.width - x(a), tone, scale);
          else drawPeaksSpan(g, peaks, s0, s1, x(a), x(b), tone, scale);
        }
      } else if (audio.reversed) drawPeaks(canvasRef.current, peaks, audio.sourceLength - to, audio.sourceLength - from, WAVE, scale);
      else if (audio.warp.length === 0) drawPeaks(canvasRef.current, peaks, from, to, WAVE, scale);
      else {
        // Warped: each stretch between markers drawn over where it plays (`from`/`to` are then
        // the clip's own time, which the markers map to the file).
        const g = prepareCanvas(canvasRef.current);
        if (!g) return;
        const dpr = window.devicePixelRatio || 1;
        const points = warpDrag ? movedPoints(warpPoints(audio), warpDrag.index, warpDrag.at) : warpPoints(audio);
        const x = (own: number) => ((own - from) / speed) * pxPerSecond * dpr;
        for (const span of warpSpans(points, from, to))
          drawPeaksSpan(g, peaks, span.sourceFrom, span.sourceTo, x(span.atFrom), x(span.atTo), WAVE, scale);
      }
    });
    return () => {
      cancelled = true;
    };
  }, [audio?.peaks.key, audio?.peaks.ready, audio?.gainDb, audio?.reversed, audio?.sourceLength, audio?.speed, warpKey, warpDrag, shown.offset, shown.length, shown.speed, loop?.start, loop?.length, pxPerSecond, visibleFrom, visibleTo, canvasWidth]);

  // Take folders: the comp, each segment from its take's waveform.
  const compKey = folder ? JSON.stringify([folder.comp, folder.takes.map((t) => [t.id, t.peaks.key, t.peaks.ready, t.start, t.offset])]) : "";
  useEffect(() => {
    if (!folder || canvasWidth <= 0) return;
    let cancelled = false;
    const loads = folder.takes.map((t) => (t.peaks.ready ? loadPeaks(t.peaks.key) : Promise.resolve(null)));
    Promise.all(loads).then((all) => {
      const c = canvasRef.current;
      if (cancelled || !c) return;
      const g = prepareCanvas(c);
      if (!g) return;
      const dpr = window.devicePixelRatio || 1;
      // The folder's time at the canvas's left edge, following a trim preview.
      const from = clip.start + (shown.offset - clip.offset) + visibleFrom / pxPerSecond;
      const x = (t: number) => (t - from) * pxPerSecond * dpr;
      for (const s of folder.comp) {
        const i = folder.takes.findIndex((t) => t.id === s.take);
        const take = folder.takes[i];
        const peaks = all[i];
        if (!take || !peaks) continue;
        const speed = take.speed ?? 1; // a stretched clip folded into takes plays its file faster or slower
        drawPeaksSpan(g, peaks, (take.offset + (s.start - take.start)) * speed, (take.offset + (s.end - take.start)) * speed, x(s.start), x(s.end), WAVE);
        g.fillStyle = "rgb(255 255 255 / 0.35)";
        if (s.start > clip.start + 1e-6) g.fillRect(x(s.start), 0, dpr, g.canvas.height);
      }
    });
    return () => {
      cancelled = true;
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [compKey, shown.offset, pxPerSecond, visibleFrom, visibleTo, canvasWidth]);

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
    ctx.fillStyle = "rgb(255 255 255 / 0.22)";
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
    const placed = clipBeats(props.grid, { start: shown.start, offset: shown.offset });
    if (loop) {
      // Beats from the first pass's start.
      const phase = phaseIn(loop.length, placed.startBeat), by = placed.startBeat - phase;
      const beatAtPx = (px: number) => placed.toBeat(px / pxPerSecond) - by;
      drawNotes(canvasRef.current, repeatedNotes(notes, loop, beatAtPx(visibleFrom), beatAtPx(visibleTo)), {
        toSeconds: (beat) => placed.toSeconds(beat + by),
        pxPerSecond,
        fromPx: visibleFrom,
        all: notes,
        fadeFrom: loop.length,
      });
      return;
    }
    drawNotes(canvasRef.current, notes, { toSeconds: placed.toSeconds, pxPerSecond, fromPx: visibleFrom, lyrics: props.vocal });
  }, [notes, props.grid.tempos, props.grid.bpm, props.grid.timeSignature, props.vocal, pxPerSecond, shown.start, shown.offset, loop?.start, loop?.length, visibleFrom, visibleTo, canvasWidth]);

  /** Where a repeat begins, in px from the clip's left edge (those on screen). */
  const joints = (() => {
    if (!loop) return [];
    if (clip.kind !== "midi") {
      const phase = phaseIn(loop.length, shown.offset);
      return passesIn(loop.length, phase + visibleFrom / pxPerSecond, phase + visibleTo / pxPerSecond).map((at) => (at - phase) * pxPerSecond);
    }
    const placed = clipBeats(props.grid, { start: shown.start, offset: shown.offset });
    const phase = phaseIn(loop.length, placed.startBeat), by = placed.startBeat - phase;
    return passesIn(loop.length, placed.toBeat(visibleFrom / pxPerSecond) - by, placed.toBeat(visibleTo / pxPerSecond) - by).map((at) => placed.toSeconds(at + by) * pxPerSecond);
  })().filter((x) => x > 1 && x < width - 1);

  const editFrom = (e: React.PointerEvent, d: Drag): ClipEdit => {
    const dx = (e.clientX - d.pointerX) / pxPerSecond;
    const free = e.altKey;
    const end = clip.start + clip.length;

    if (d.kind === "move") {
      // Moving by the pointer's delta keeps the grab point under the pointer; the start snaps.
      // The track whose row the clip's middle is over (automation lanes count as their track's).
      const tops = props.trackTops;
      const middle = tops[trackIndex] + props.trackHeight / 2 + (e.clientY - d.pointerY);
      const trackIndexNow = Math.min(tops.length - 1, trackIndexAt(tops, Infinity, Math.max(0, middle)));
      const start = Math.max(0, props.snapMove(clip.id, clip.start + dx, clip.length, trackIndexNow, free));
      return { clipId: clip.id, trackIndex: trackIndexNow, start, length: clip.length, offset: clip.offset };
    }

    if (d.kind === "slip") {
      // The content slides under the clip, which stays put: dragging right shows earlier content.
      // A clip that repeats has no end to slide to: it goes round.
      if (clip.loop) return { clipId: clip.id, trackIndex, start: clip.start, length: clip.length, offset: clip.offset - dx };
      const maxOffset = sourced ? Math.max(0, sourced.sourceLength / (sourced.kind === "audio" ? sourced.speed : 1) - clip.length) : Infinity;
      const offset = Math.min(maxOffset, Math.max(0, clip.offset - dx));
      return { clipId: clip.id, trackIndex, start: clip.start, length: clip.length, offset };
    }

    if ((d.kind === "stretch-start" || d.kind === "stretch-end") && audio) {
      // The part of the file it plays now, over the new range: an edge moves, the other stays.
      // Its speed stays within what the engine takes (a following clip: its own tempo's range).
      const [lo, hi] = stretchLengths(audio);
      if (d.kind === "stretch-end") {
        const snapped = props.snapEdge(clip.id, end + dx, trackIndex, free);
        const length = Math.min(hi, Math.max(lo, snapped - clip.start));
        const scale = length / clip.length;
        return { clipId: clip.id, trackIndex, start: clip.start, length, offset: clip.offset * scale, speed: audio.speed / scale };
      }
      const snapped = props.snapEdge(clip.id, clip.start + dx, trackIndex, free);
      const length = Math.min(hi, Math.max(lo, end - Math.max(0, snapped)));
      const scale = length / clip.length;
      return { clipId: clip.id, trackIndex, start: end - length, length, offset: clip.offset * scale, speed: audio.speed / scale };
    }

    if (d.kind === "repeat") {
      const newEnd = Math.max(clip.start + MIN_CLIP_LENGTH, props.snapEdge(clip.id, end + dx, trackIndex, free));
      const edit = { clipId: clip.id, trackIndex, start: clip.start, length: newEnd - clip.start, offset: clip.offset };
      if (newEnd <= end) return edit;
      const placed = clipBeats(props.grid, clip);
      return { ...edit, offset: 0, loop: clip.kind === "midi" ? { start: placed.startBeat, length: placed.toBeat(clip.length) - placed.startBeat } : { start: clip.offset, length: clip.length } };
    }

    if (d.kind === "trim-end") {
      const maxEnd = sourced && !clip.loop ? clip.start + (sourced.sourceLength / (sourced.kind === "audio" ? sourced.speed : 1) - clip.offset) : Infinity;
      const newEnd = Math.min(maxEnd, Math.max(clip.start + MIN_CLIP_LENGTH, props.snapEdge(clip.id, end + dx, trackIndex, free)));
      return { clipId: clip.id, trackIndex, start: clip.start, length: newEnd - clip.start, offset: clip.offset };
    }

    // trim-start: the right edge stays put; the source slides under the clip.
    const minStart = clip.loop ? 0 : Math.max(0, clip.start - clip.offset);
    const newStart = Math.min(end - MIN_CLIP_LENGTH, Math.max(minStart, props.snapEdge(clip.id, clip.start + dx, trackIndex, free)));
    const delta = newStart - clip.start;
    return { clipId: clip.id, trackIndex, start: newStart, length: clip.length - delta, offset: clip.offset + delta };
  };

  const kindOf = (d: Drag): DragKind =>
    d.kind === "move" ? "move" : d.kind === "slip" ? "slip" : d.kind.startsWith("stretch") ? "stretch" : "trim";

  const kindAt = (e: React.PointerEvent): Drag["kind"] => {
    const box = (e.currentTarget as HTMLElement).getBoundingClientRect();
    const x = e.clientX - box.left;
    if (width > EDGE_PX * 4) {
      if (x <= EDGE_PX) return "trim-start";
      if (x >= width - EDGE_PX) return repeats && !e.ctrlKey && !e.metaKey && e.clientY - box.top < REPEAT_ZONE_PX ? "repeat" : "trim-end";
    }
    return "move";
  };

  return (
    <div
      className="clip"
      data-clip-id={clip.id}
      data-selected={selected}
      data-missing={sourced?.missing ?? false}
      data-muted={!!clip.muted}
      data-kind={clip.kind}
      data-dragging={preview !== null}
      data-narrow={width <= EDGE_PX * 4}
      data-reversed={audio?.reversed ?? false}
      data-repeats={!!loop}
      style={{ transform: `translate(${left}px, ${laneShift}px)`, width, "--clip-colour": colour, "--clip-ink": inkOn(colour) } as React.CSSProperties}
      aria-label={label}
      onContextMenu={(e) => {
        // On the clip itself: its dialogs and menus are portals, but React passes their events up.
        if (!props.menuItems || !e.currentTarget.contains(e.target as Node)) return;
        // The menu is about what's selected: a clip outside the selection becomes it.
        if (!selected) props.onPress(clip.id, false);
        openContextMenu(e, label, props.menuItems(clip.id, { rename: () => setRenaming(true), tools: audio && width > EDGE_PX * 4 ? tools.current : [] }));
      }}
      onPointerDown={(e) => {
        if (fromDialog(e)) {
          // The dialog's own: no selection, no drag, no pointer capture (its buttons would miss their clicks).
          e.stopPropagation();
          return;
        }
        if (e.button !== 0) return;
        e.stopPropagation();
        // Ctrl+Alt: slip the content (not a take folder, whose takes are comped instead).
        const slip = (e.ctrlKey || e.metaKey) && e.altKey && clip.kind !== "takes";
        // Ctrl at an audio clip's edge: stretch it from that edge.
        const at = kindAt(e);
        const stretch = !slip && !!audio && !audio.loop && (e.ctrlKey || e.metaKey) && at !== "move";
        // Selection changes on press (instant feedback), not on release.
        const toggle = !slip && !stretch && (e.ctrlKey || e.metaKey || e.shiftKey);
        const wasSelected = selected;
        if (!stretch && !props.onPress(clip.id, toggle)) return;
        e.currentTarget.setPointerCapture(e.pointerId);
        drag.current = {
          kind: slip ? "slip" : stretch ? (at === "trim-start" ? "stretch-start" : "stretch-end") : at,
          pointerX: e.clientX,
          pointerY: e.clientY,
          started: false,
          narrowOnClick: wasSelected && !toggle && !stretch,
          stretchPress: stretch,
        };
      }}
      onPointerMove={(e) => {
        const d = drag.current;
        if (!d && fromDialog(e)) return;
        if (!d) {
          // Hover: show which edit a press would start.
          const k = kindAt(e);
          e.currentTarget.style.cursor = k === "move" ? "" : k === "repeat" ? "e-resize" : audio && !audio.loop && (e.ctrlKey || e.metaKey) ? "col-resize" : "ew-resize";
          return;
        }
        if (!d.started && Math.hypot(e.clientX - d.pointerX, e.clientY - d.pointerY) < DRAG_THRESHOLD_PX) return;
        if (!d.started && d.stretchPress) props.onPress(clip.id, false);
        d.started = true;
        props.onPreview(editFrom(e, d), kindOf(d));
      }}
      onPointerUp={(e) => {
        const d = drag.current;
        drag.current = null;
        if (!d) return;
        if (!d.started) {
          if (d.stretchPress) props.onPress(clip.id, true);
          if (d.narrowOnClick) props.onClick(clip.id);
          return;
        }
        const edit = editFrom(e, d);
        const kind = kindOf(d);
        const changed =
          edit.start !== clip.start || edit.length !== clip.length || edit.offset !== clip.offset || edit.trackIndex !== trackIndex;
        if (changed) props.onCommit(edit, kind);
        else props.onPreview(null, kind);
      }}
      onDoubleClick={(e) => {
        e.stopPropagation();
        if (fromDialog(e)) return;
        if (clip.kind === "midi" || clip.kind === "takes") props.onOpen?.(clip.id);
        // An audio clip that follows the tempo: a warp marker on the moment of its file
        // double-clicked (a clip that doesn't would start following it: a menu choice, not a slip).
        if (audio && !audio.followTempo) props.onNotice?.(t("Turn on Follow Tempo (clip menu) to add warp markers."));
        else if (audio) {
          const x = e.clientX - e.currentTarget.getBoundingClientRect().left;
          void send({ type: "clip.warp", id: audio.id, add: sourceAtClipX(audio, x, pxPerSecond) }).then((r) => {
            if (!r.ok && r.error) props.onNotice?.(r.error);
          });
        }
      }}
      onPointerCancel={() => {
        drag.current = null;
        props.onPreview(null, "move");
      }}
    >
      {/* Grips that show where to drag to resize (the whole edge zone works). */}
      <span className="clip-grip" data-edge="start" aria-hidden="true" />
      <span className="clip-grip" data-edge="end" aria-hidden="true" />
      {repeats && (
        <svg className="clip-repeat-grip" viewBox="0 0 10 10" aria-hidden="true">
          <path d="M8.2 3.4A3.6 3.6 0 1 0 8.6 5.6M8.6 1.2v2.4H6.2" />
        </svg>
      )}
      {joints.map((x) => <span key={x.toFixed(1)} className="clip-joint" style={{ left: x }} aria-hidden="true" />)}
      <div className="clip-name">
        {(folder || midiTakes) && (
          <svg className="clip-takes-icon" viewBox="0 0 12 12" aria-hidden="true">
            <path d="M2 3.5h8M2 6h8M2 8.5h5" />
          </svg>
        )}
        {renaming ? (
          <RenameField
            initial={clip.name}
            label={t("Clip name")}
            className="clip-rename"
            onDone={(name) => {
              setRenaming(false);
              if (name === null || !name.trim() || name.trim() === clip.name) return;
              void send({ type: "clip.rename", id: clip.id, name }).then((r) => !r.ok && props.onNotice?.(r.error));
            }}
          />
        ) : (
          clip.name
        )}
        {folder && <span className="clip-takes"> · {folder.takes.length} takes</span>}
        {/* A vocal clip sung by its own voice, not its track's. */}
        {clip.kind === "midi" && clip.voice && (
          <span className="clip-singer" data-error={!!clip.voice.error}> · {sungName(clip.voice)}</span>
        )}
        {sourced?.missing && " (missing file)"}
      </div>
      {props.silent && <SilentPhrases silent={props.silent} from={clip.start} to={clip.start + clip.length} toX={(s) => (s - clip.start) * pxPerSecond} />}
      {canvasWidth > 0 && props.vocalView && (
        <canvas ref={voiceCanvas} className="clip-wave clip-voice" style={{ left: visibleFrom, width: canvasWidth }} aria-hidden="true" />
      )}
      {canvasWidth > 0 && (
        <canvas ref={canvasRef} className="clip-wave" style={{ left: visibleFrom, width: canvasWidth }} aria-hidden="true" />
      )}
      {audio && width > EDGE_PX * 4 && (
        <ClipAudioTools clip={audio} toolsRef={tools} width={width} height={props.trackHeight - 7} pxPerSecond={pxPerSecond} onNotice={props.onNotice} onEditPitch={props.onOpen} />
      )}
      {/* The hits in a selected clip's audio, offered as markers (not while one is dragged). */}
      {audio && selected && audio.followTempo && !loop && !audio.reversed && !audio.missing && !warpDrag && width > EDGE_PX * 4 && (
        <WarpOffers clip={audio} width={width} pxPerSecond={pxPerSecond} onNotice={props.onNotice} />
      )}
      {audio && width > EDGE_PX * 4 && (
        <WarpMarkers clip={audio} width={width} pxPerSecond={pxPerSecond} dragging={warpDrag} onDrag={setWarpDrag} onNotice={props.onNotice} />
      )}
      {midiTakes && width > EDGE_PX * 4 && <ClipTakes clip={midiTakes} onNotice={props.onNotice} />}
    </div>
  );
}

/** The lengths an audio clip can be stretched to: its speed between 25% and 400%, or for a clip
 *  that follows the tempo, its own tempo between 30 and 400 BPM (daw/ClipStretch, daw/ClipTempo). */
export function stretchLengths(clip: AudioClipState): [number, number] {
  if (clip.followTempo) return [(clip.length * 30) / clip.bpm, (clip.length * 400) / clip.bpm];
  return [(clip.length * clip.speed) / 4, (clip.length * clip.speed) / 0.25];
}
