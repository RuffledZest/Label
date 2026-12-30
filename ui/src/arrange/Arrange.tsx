import { askWhatCauses } from "../mixer/causes";
import { useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { flushSync } from "react-dom";
import { send, sendDroppedFiles } from "../bridge/client";
import type { ClipState, Command, InstrumentPreset, KnownPlugin, ProjectState } from "../bridge/protocol";
import { Menu, type MenuItem } from "../components/Menu";
import type { Actions } from "../state/actions";
import type { CommandId } from "../keys/keymap";
import { openContextMenu } from "../components/ContextMenu";
import { onePerPlugin, pluginMenuName } from "../settings/pluginName";
import { transport } from "../state/transport";
import { Clip, type ClipEdit, type DragKind } from "./Clip";
import {
  DEFAULT_PX_PER_SECOND,
  HEADER_WIDTH,
  MAX_PX_PER_SECOND,
  MIN_PX_PER_SECOND,
  RULER_HEIGHT,
  TEMPO_HEIGHT,
  TEMPO_LANE_HEIGHT,
  MARKER_LANE_HEIGHT,
  METER_LANE_HEIGHT,
  AUTOMATION_HEIGHT,
  TRACK_HEIGHTS,
  trackIndexAt,
  trackRows,
} from "./layout";
import { setTrackSize, stepTrackSize, useTrackSize } from "./trackHeight";
import { AutomationHeader, AutomationLane, masterOwner } from "../automation/AutomationLane";
import { EmptySong } from "./EmptySong";
import { BROWSER_DRAG, draggedItem, type BrowserItem } from "../browser/items";
import { refreshTrackTemplates, useTrackTemplates } from "../templates/trackTemplates";
import { TrackTemplatesDialog } from "../templates/TrackTemplatesDialog";
import { Playhead } from "./Playhead";
import { Ruler } from "./Ruler";
import { TempoLane, addTempoAtPlayhead } from "./TempoLane";
import { MeterLane, addMeterAtPlayhead } from "./MeterLane";
import { MarkerLane, addMarkerAtPlayhead } from "./MarkerLane";
import { EndMarker, PastEnd } from "./SongEnd";
import { barAt, beatAt, beatOfBar, beatSeconds, gridMask, secondsAt, snap, snapStep, type Grid } from "./time";
import { LiveTake } from "./LiveTake";
import { currentLanguage, t } from "../i18n/i18n";
import { RangeBar, RangeShade } from "./Range";
import { TrackHeader } from "./TrackHeader";
import { rowsToDraw } from "./clipView";
import { useSteady } from "./useSteady";
import { dropTarget, visibleTracks, type Move, type TrackRows } from "./trackOrder";
import { nudgeDelta } from "./nudge";
import { canRepeat } from "./repeats";
import { askToQuantize } from "./quantizeAudio";
import { fitZoom, onZoomRequest, ZOOM_STEP, type ZoomRequest } from "./zoom";
import "./arrange.css";

type Props = {
  project: ProjectState;
  /** Selected clip ids, the most recently clicked last. */
  selection: string[];
  onSelect: (ids: string[]) => void;
  /** The track the user is on (state/currentTrack.ts), and choosing one from its header. */
  currentTrack: string | null;
  onChooseTrack: (id: string) => void;
  onNotice: (message: string) => void;
  instrumentPresets: InstrumentPreset[];
  /** Third-party instruments (VST3) for the + Track menu. */
  instrumentPlugins: KnownPlugin[];
  onOpenEditor: (clipId: string) => void;
  onImport: () => void;
  onOpenSong: () => void;
  onOpenRecent: (path: string) => void;
  /** Something dragged from the browser panel was dropped here (no track: below the last one). */
  onDropItem: (item: BrowserItem, at: { trackId?: string; time: number }) => void;
  /** Starts a new song from a template (the empty song's template chips). */
  onStartFromTemplate: (id: string) => void;
  /** What the right-click menus do with the selected clips, and each command's key ("" for none). */
  actions: Pick<Actions, "cut" | "copy" | "duplicate" | "deleteClip" | "split" | "browseInstruments" | "selectAll" | "muteClips" | "joinClips" | "repeatClips">;
  keyOf: (id: CommandId) => string;
};

type DropTarget = { trackIndex: number; time: number };

/** A drag-to-select box in lane coordinates (px). `base` is the selection it adds to. */
type Marquee = { x0: number; y0: number; x1: number; y1: number; base: string[]; pointerId: number; active: boolean };

const MAGNET_PX = 10; // a dragged edge this close to another clip's edge sticks to it

export function Arrange({ project, selection, onSelect, currentTrack, onChooseTrack, onNotice, instrumentPresets, instrumentPlugins, onOpenEditor, onImport, onOpenSong, onOpenRecent, onDropItem, onStartFromTemplate, actions, keyOf }: Props) {
  const scroller = useRef<HTMLDivElement>(null);
  const trackTemplates = useTrackTemplates();
  const [trackTemplatesOpen, setTrackTemplatesOpen] = useState(false);
  const [pxPerSecond, setPxPerSecond] = useState(DEFAULT_PX_PER_SECOND);
  const [view, setView] = useState({ left: 0, width: 800, top: 0, bottom: 1200 });
  // The drag in progress, per clip: one entry, or one per selected clip for a group move.
  const [previews, setPreviews] = useState<Record<string, ClipEdit>>({});
  const [marquee, setMarquee] = useState<Marquee | null>(null);
  const [drop, setDrop] = useState<DropTarget | null>(null);
  // A track header being dragged to a new place: which, and where its line is (null: it stays).
  const [reorder, setReorder] = useState<{ id: string; lineY: number | null } | null>(null);
  const headersRef = useRef<HTMLDivElement>(null);
  const nudgeRef = useRef<((direction: -1 | 1, fine: boolean) => boolean) | null>(null);
  // Ends a header drag still going (without moving the track) when the view goes away.
  const endReorder = useRef<(() => void) | null>(null);
  useEffect(() => () => endReorder.current?.(), []);
  const zoomAnchor = useRef<{ time: number; screenX: number } | null>(null);

  const grid: Grid = useMemo(
    () => ({ bpm: project.bpm, timeSignature: project.timeSignature, tempos: project.tempos, meters: project.timeSignatures }),
    [project.bpm, project.timeSignature, project.tempos, project.timeSignatures],
  );
  /** Seconds of the first bars, from the song's start. */
  const firstBars = (bars: number) => secondsAt(grid, beatOfBar(grid, bars + 1));
  // The rows the arrange view shows: a collapsed folder's tracks are hidden (they still play).
  const tracks = useMemo(() => visibleTracks(project.tracks), [project.tracks]);

  // Dragging a track header (past a few pixels, so clicks and double-clicks stay clicks) moves the
  // track; Escape cancels. The line shows where it lands; the engine moves it on release.
  const startReorder = (e: React.PointerEvent<HTMLDivElement>, id: string) => {
    const container = headersRef.current;
    if (!container) return;
    const { pointerId, clientY: startY } = e;
    const header = e.currentTarget;
    let active = false;
    let target: (Move & { lineY: number }) | null = null;
    const all = project.tracks;
    const rows = (): TrackRows[] =>
      [...container.querySelectorAll<HTMLElement>(":scope > .track-rows[data-track]")].map((row) => {
        const r = row.getBoundingClientRect();
        const t = all.find((x) => x.id === row.dataset.track);
        return { id: row.dataset.track!, kind: t?.kind ?? "", parent: t?.parent ?? null, collapsed: t?.collapsed, top: r.top, bottom: r.bottom };
      });
    endReorder.current?.();
    const finish = () => {
      endReorder.current = null;
      window.removeEventListener("blur", onBlur);
      window.removeEventListener("pointermove", onMove);
      window.removeEventListener("pointerup", onUp);
      window.removeEventListener("pointercancel", onCancel);
      window.removeEventListener("keydown", onKey, true);
      setReorder(null);
    };
    const onMove = (ev: PointerEvent) => {
      if (ev.pointerId !== pointerId) return;
      // The release went somewhere this window didn't hear (another app, a plugin's window).
      if (ev.buttons === 0) return finish();
      if (!active && Math.abs(ev.clientY - startY) < 5) return;
      if (!active) {
        active = true;
        try {
          header.setPointerCapture(pointerId);
        } catch {}
      }
      target = dropTarget(rows(), ev.clientY, id, all);
      setReorder({ id, lineY: target ? target.lineY - container.getBoundingClientRect().top : null });
    };
    const onUp = (ev: PointerEvent) => {
      if (ev.pointerId !== pointerId) return;
      finish();
      if (active && target)
        send({ type: "track.move", id, before: target.before, ...(target.into ? { into: target.into } : {}) }).then((r) => {
          if (!r.ok) onNotice(r.error);
        });
    };
    const onCancel = (ev: PointerEvent) => {
      if (ev.pointerId === pointerId) finish();
    };
    const onKey = (ev: KeyboardEvent) => {
      if (ev.key !== "Escape" || !active) return;
      ev.preventDefault();
      ev.stopPropagation();
      active = false;
      finish();
    };
    const onBlur = () => finish();
    endReorder.current = finish;
    window.addEventListener("blur", onBlur);
    window.addEventListener("pointermove", onMove);
    window.addEventListener("pointerup", onUp);
    window.addEventListener("pointercancel", onCancel);
    window.addEventListener("keydown", onKey, true);
  };
  // Rows: each track, then the automation lanes open under it.
  const trackSize = useTrackSize();
  const trackHeight = TRACK_HEIGHTS[trackSize];
  const rows = useMemo(() => trackRows(tracks, trackHeight), [tracks, trackHeight]);
  const busNames = new Map(tracks.filter((t) => t.kind === "bus").map((t) => [t.id, t.name]));
  const contentWidth = Math.max(view.width + 1, (Math.max(project.length, project.end) + 60) * pxPerSecond);

  // A new song state means the engine has applied (or rejected) the drag; drop the preview.
  useEffect(() => setPreviews({}), [project]);

  // Another song starts at its beginning and first track, not where the last one was scrolled to
  // (its first clip's button would be off to the left). It opens stopped: said here, before the
  // engine's next tick, or the last song's playhead would scroll the view along once more.
  useLayoutEffect(() => {
    transport.setLocal({ playing: false, position: 0 });
    scroller.current?.scrollTo(0, 0);
  }, [project.song]);

  // Track the visible range, so only on-screen waveforms, notes and ruler marks are drawn.
  useEffect(() => {
    const el = scroller.current!;
    let frame = 0;
    const measure = () => {
      frame = 0;
      const left = el.scrollLeft, width = el.clientWidth - HEADER_WIDTH;
      // The scroll a zoom makes is already in `view` (zoomTo), to within the browser's rounding.
      const { top, bottom } = rowsToDraw(el.scrollTop, el.clientHeight);
      setView((v) => (v.width === width && Math.abs(v.left - left) < 1 && v.top === top && v.bottom === bottom ? v : { left, width, top, bottom }));
    };
    const schedule = () => {
      if (!frame) frame = requestAnimationFrame(measure);
    };
    const observer = new ResizeObserver(schedule);
    observer.observe(el);
    el.addEventListener("scroll", schedule, { passive: true });
    measure();
    return () => {
      observer.disconnect();
      el.removeEventListener("scroll", schedule);
      cancelAnimationFrame(frame);
    };
  }, []);

  // ← / → (Alt: fine) when the keyboard isn't in a field, a slider, a marker or another control
  // with its own arrow keys.
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.defaultPrevented || e.ctrlKey || e.metaKey || e.shiftKey) return;
      if (e.key !== "ArrowLeft" && e.key !== "ArrowRight") return;
      const target = e.target as HTMLElement;
      if (target !== document.body && !target.closest(".arrange-lanes")) return;
      if (target.closest("input, textarea, select, [contenteditable='true'], [role=slider], .automation-lane")) return;
      // Alt+arrow is also the WebView's Back/Forward: never let it through from here.
      if (e.altKey) e.preventDefault();
      // An open piano roll, Vocal Editor or Takes editor has the clip selected: its keys are its own.
      if (document.querySelector(".piano-roll:not(.pitch-view)")) return; // the pitch view takes no arrow keys
      // A held key: one nudge per press (repeats would send moves from positions not yet updated).
      if (e.repeat) return e.preventDefault();
      if (nudgeRef.current?.(e.key === "ArrowLeft" ? -1 : 1, e.altKey)) e.preventDefault();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, []);

  const songSeconds = Math.max(project.length, project.end);
  const zoomRef = useRef({ songSeconds, viewWidth: view.width, pxPerSecond });
  zoomRef.current = { songSeconds, viewWidth: view.width, pxPerSecond };
  /** Zooms so that `time` is at `screenX`. The view moves in the same step: left to the scroll event
      that follows, everything would be drawn a second time. */
  const zoomTo = (wanted: number, time: number, screenX: number) => {
    const { songSeconds, viewWidth } = zoomRef.current;
    const next = Math.min(MAX_PX_PER_SECOND, Math.max(MIN_PX_PER_SECOND, wanted));
    if (next === zoomRef.current.pxPerSecond) return;
    zoomAnchor.current = { time, screenX };
    setPxPerSecond(next);
    const furthest = Math.max(1, (songSeconds + 60) * next - viewWidth);
    setView((v) => ({ ...v, left: Math.min(furthest, Math.max(0, time * next - screenX)) }));
  };

  // Ctrl + wheel zooms around the pointer: the time under it stays under it. A mouse or touchpad
  // sends several steps per frame; they are added up and drawn once.
  useEffect(() => {
    const el = scroller.current!;
    let frame = 0, delta = 0, clientX = 0, taller = 0;
    const apply = () => {
      const pps = zoomRef.current.pxPerSecond;
      const screenX = clientX - el.getBoundingClientRect().left - HEADER_WIDTH;
      const factor = Math.exp(-delta * 0.0015);
      frame = delta = 0;
      flushSync(() => zoomTo(pps * factor, (el.scrollLeft + screenX) / pps, screenX));
    };
    const onWheel = (e: WheelEvent) => {
      if (!e.ctrlKey) return;
      e.preventDefault();
      if (e.shiftKey) {
        // Taller or lower tracks, as Ctrl+Shift+scroll does for the note editors' rows. Shift turns the
        // wheel sideways; a touchpad's small steps add up to one.
        taller -= e.deltaY || e.deltaX;
        if (Math.abs(taller) < 60) return;
        stepTrackSize(taller > 0 ? 1 : -1);
        taller = 0;
        return;
      }
      delta += e.deltaY;
      clientX = e.clientX;
      if (!frame) frame = requestAnimationFrame(apply);
    };
    el.addEventListener("wheel", onWheel, { passive: false });
    return () => {
      el.removeEventListener("wheel", onWheel);
      cancelAnimationFrame(frame);
    };
  }, []);

  // The zoom buttons and Z: in and out around the middle of the view, or the whole song.
  const zoom = (kind: ZoomRequest) => {
    const el = scroller.current;
    if (!el) return;
    const { songSeconds, viewWidth, pxPerSecond: pps } = zoomRef.current;
    if (kind === "fit") {
      el.scrollLeft = 0; // also when the zoom is already right
      return zoomTo(fitZoom(songSeconds, viewWidth, MIN_PX_PER_SECOND, MAX_PX_PER_SECOND), 0, 0);
    }
    const screenX = viewWidth / 2;
    zoomTo(kind === "in" ? pps * ZOOM_STEP : pps / ZOOM_STEP, (el.scrollLeft + screenX) / pps, screenX);
  };
  useEffect(() => onZoomRequest(zoom), []);

  useLayoutEffect(() => {
    const anchor = zoomAnchor.current;
    if (!anchor || !scroller.current) return;
    zoomAnchor.current = null;
    scroller.current.scrollLeft = Math.max(0, anchor.time * pxPerSecond - anchor.screenX);
  }, [pxPerSecond]);

  const step = snapStep(grid, pxPerSecond);
  // Bar and beat lines behind the lanes (arrange.css), following the tempo map.
  const mask = useMemo(() => gridMask(grid, pxPerSecond, contentWidth), [project.tempos, project.bpm, project.timeSignature, project.timeSignatures, pxPerSecond, contentWidth]);
  const selected = new Set(selection);

  // Where each clip lives, for group drags.
  const located = new Map<string, { clip: ClipState; trackIndex: number }>();
  tracks.forEach((t, trackIndex) => t.clips.forEach((clip) => located.set(clip.id, { clip, trackIndex })));

  /** The clips that move with this one: the whole selection, if it's part of it. */
  const groupOf = (clipId: string) => (selected.has(clipId) && selection.length > 1 ? selection : [clipId]);

  /** Edges of the clips on a track that aren't being dragged: what a dragged edge sticks to. */
  const edgesOn = (trackIndex: number, moving: Set<string>) =>
    (tracks[trackIndex]?.clips ?? []).filter((c) => !moving.has(c.id)).flatMap((c) => [c.start, c.start + c.length]);

  /** A moved clip's start: within MAGNET_PX of a neighbour's edge it butts up against it, else the grid. */
  const snapMove = (clipId: string, start: number, length: number, trackIndex: number, free: boolean) => {
    if (free) return Math.max(0, start);
    let best = snap(start, step);
    let bestDistance = MAGNET_PX / pxPerSecond;
    for (const edge of edgesOn(trackIndex, new Set(groupOf(clipId))))
      for (const candidate of [edge, edge - length]) {
        const distance = Math.abs(start - candidate);
        if (distance < bestDistance && candidate >= 0) [best, bestDistance] = [candidate, distance];
      }
    return best;
  };

  /** A trimmed edge: the same rule. */
  const snapEdge = (clipId: string, time: number, trackIndex: number, free: boolean) => {
    if (free) return Math.max(0, time);
    let best = snap(time, step);
    let bestDistance = MAGNET_PX / pxPerSecond;
    for (const edge of edgesOn(trackIndex, new Set([clipId]))) {
      const distance = Math.abs(time - edge);
      if (distance < bestDistance) [best, bestDistance] = [edge, distance];
    }
    return best;
  };

  /** One clip's drag applied to its whole group: the same time and lane shift, kept in range. */
  const groupEdits = (lead: ClipEdit): ClipEdit[] => {
    const origin = located.get(lead.clipId);
    const ids = groupOf(lead.clipId);
    if (!origin || ids.length === 1) return [lead];
    const members = ids.map((id) => located.get(id)).filter((m) => m !== undefined);
    const dt = Math.max(lead.start - origin.clip.start, -Math.min(...members.map((m) => m.clip.start)));
    let lanes = lead.trackIndex - origin.trackIndex;
    lanes = Math.max(lanes, -Math.min(...members.map((m) => m.trackIndex)));
    lanes = Math.min(lanes, tracks.length - 1 - Math.max(...members.map((m) => m.trackIndex)));
    return members.map(({ clip, trackIndex }) => ({
      clipId: clip.id,
      trackIndex: trackIndex + lanes,
      start: clip.start + dt,
      length: clip.length,
      offset: clip.offset,
    }));
  };

  /** Folder and bus rows hold no clips: a clip dragged over one stays on its own track. */
  const holdsClips = (trackIndex: number) => {
    const kind = tracks[trackIndex]?.kind;
    return kind !== undefined && kind !== "folder" && kind !== "bus";
  };
  const onClipRows = (edits: ClipEdit[]) =>
    edits.map((e) => (holdsClips(e.trackIndex) ? e : { ...e, trackIndex: located.get(e.clipId)?.trackIndex ?? e.trackIndex }));

  // ← / → nudge the selected clips by a grid step (Alt: 10 ms), as one move (ripple applies).
  nudgeRef.current = (direction: -1 | 1, fine: boolean) => {
    const members = selection.map((id) => located.get(id)).filter((m) => m !== undefined);
    if (members.length === 0) return false;
    const dt = nudgeDelta(members.map((m) => m.clip.start), direction, step, fine);
    if (Math.abs(dt) < 1e-9) return true;
    const first = members.reduce((a, b) => (b.clip.start < a.clip.start ? b : a)); // the one on the grid
    send({ type: "clip.move", moves: members.map((m) => ({ id: m.clip.id, start: m.clip.start + dt })), anchor: first.clip.id }).then((r) => {
      if (!r.ok) onNotice(r.error);
    });
    return true;
  };

  const showPreview = (edit: ClipEdit | null, kind: DragKind) => {
    if (!edit) return setPreviews({});
    const edits = onClipRows(kind === "move" ? groupEdits(edit) : [edit]);
    setPreviews(Object.fromEntries(edits.map((e) => [e.clipId, e])));
  };

  /** Press on a clip. Plain: select it (keeping the group it's in, so the group can be dragged). Ctrl/Shift: toggle. */
  const pressClip = (id: string, toggle: boolean) => {
    if (toggle) {
      if (selected.has(id)) {
        onSelect(selection.filter((s) => s !== id));
        return false; // just deselected: nothing to drag
      }
      onSelect([...selection, id]);
      return true;
    }
    if (!selected.has(id)) onSelect([id]);
    return true;
  };

  const seek = (time: number) => {
    transport.setLocal({ position: time });
    send({ type: "transport.seek", time });
  };

  const commit = async (edit: ClipEdit, kind: DragKind) => {
    const edits = onClipRows(kind === "move" ? groupEdits(edit) : [edit]);
    setPreviews(Object.fromEntries(edits.map((e) => [e.clipId, e])));
    const reply =
      kind === "move"
        ? await send({
            type: "clip.move",
            anchor: edit.clipId,
            moves: edits.map((e) => ({
              id: e.clipId,
              start: e.start,
              trackId: e.trackIndex !== located.get(e.clipId)?.trackIndex ? tracks[e.trackIndex]?.id : undefined,
            })),
          })
        : edit.loop
          ? await send({ type: "clip.loop", loops: [{ id: edit.clipId, length: edit.length }] })
        : kind === "stretch"
          ? await send({ type: "clip.setStretch", id: edit.clipId, start: edit.start, length: edit.length })
          : await send({ type: "clip.trim", id: edit.clipId, start: edit.start, length: edit.length, offset: edit.offset, ...(kind === "slip" ? { slip: true } : {}) });
    if (!reply.ok) {
      setPreviews({});
      onNotice(reply.error);
    }
  };

  // ---- Right-click menus -----------------------------------------------------
  const clipMenu = (id: string, own: { rename: () => void; tools: MenuItem[] }): MenuItem[] => {
    const clip = located.get(id)?.clip;
    if (!clip) return [];
    const ids = groupOf(id);
    const now = transport.positionNow();
    const under = ids.some((i) => {
      const c = located.get(i)?.clip;
      return c !== undefined && now > c.start && now < c.start + c.length;
    });
    // One clip's own items make no sense for several at once.
    const alone = ids.length === 1;
    const repeating = ids.every((i) => located.get(i)?.clip.loop);
    const repeatable = ids.some((i) => {
      const at = located.get(i);
      return at && (at.clip.loop || canRepeat(at.clip, tracks[at.trackIndex]?.kind === "vocal"));
    });
    return [
      ...(alone && clip.kind !== "audio" ? [{ label: clip.kind === "takes" ? t("Open Takes") : t("Edit Notes"), onSelect: () => onOpenEditor(id) }] : []),
      ...(alone ? [{ label: t("Rename"), onSelect: own.rename }, { separator: true as const }] : []),
      { label: t("Cut"), shortcut: keyOf("cut"), onSelect: actions.cut },
      { label: t("Copy"), shortcut: keyOf("copy"), onSelect: actions.copy },
      { label: t("Duplicate"), shortcut: keyOf("duplicate"), onSelect: () => void actions.duplicate() },
      ...(repeatable ? [{ label: repeating ? t("Stop Repeating") : t("Repeat"), shortcut: keyOf("repeatClips"), onSelect: () => void actions.repeatClips() }] : []),
      ...(repeating
        ? [{ label: t("Separate Repeats"), onSelect: () => void send({ type: "clip.unloop", ids, separate: true }).then((r) => (r.ok ? onSelect(r.ids) : onNotice(r.error))) }]
        : []),
      { label: t("Split at Playhead"), shortcut: keyOf("split"), disabled: !under, onSelect: () => void actions.split() },
      // Several clips of one track; the engine says why when they can't be one.
      ...(!alone ? [{ label: t("Join Clips"), shortcut: keyOf("joinClips"), disabled: new Set(ids.map((i) => located.get(i)?.trackIndex)).size > 1, onSelect: () => void actions.joinClips() }] : []),
      // Together: one set of moves for all of them (a drum kit's microphones).
      ...(!alone && ids.every((i) => located.get(i)?.clip.kind === "audio") ? [{ label: t("Quantize Audio…"), onSelect: () => askToQuantize(ids) }] : []),
      { label: ids.every((i) => located.get(i)?.clip.muted) ? t("Unmute") : t("Mute"), shortcut: keyOf("muteClips"), disabled: ids.some((i) => located.get(i)?.clip.kind === "takes"), onSelect: actions.muteClips },
      { label: t("Delete"), shortcut: keyOf("deleteClip"), onSelect: actions.deleteClip },
      ...(alone && own.tools.length ? [{ separator: true as const }, ...own.tools] : []),
    ];
  };

  /** Empty space on a track: what can go there, at the grid line by the pointer (Alt: exactly
      there). A new clip fills the bar the pointer is in, as a double-click's does. */
  const laneMenu = (track: ProjectState["tracks"][number], time: number, pointer: number): MenuItem[] => {
    const report = (r: { ok: boolean; error?: string }) => {
      if (!r.ok && r.error) onNotice(r.error);
    };
    const holds = track.kind !== "bus" && track.kind !== "folder";
    return [
      ...(track.kind === "instrument" || track.kind === "vocal" ? [{ label: t("Add MIDI Clip Here"), onSelect: () => addClipAt(track.id, pointer) }] : []),
      ...(holds
        ? [
            {
              label: t("Paste Here"),
              disabled: !project.canPaste,
              onSelect: () =>
                void send({ type: "clip.paste", trackId: track.id, start: time, exact: true }).then((r) => {
                  if (r.ok) onSelect(r.ids);
                  else report(r);
                }),
            },
          ]
        : []),
      { label: t("Add Marker Here"), onSelect: () => void send({ type: "marker.add", beat: beatAt(grid, time) }).then(report) },
      { separator: true },
      { label: t("Select All Clips"), shortcut: keyOf("selectAll"), onSelect: actions.selectAll },
    ];
  };

  /** The kinds of track that can be added: + Track's menu, and the empty space's below the tracks. */
  const addTrackItems = (): MenuItem[] => [
    { label: t("Audio Track"), onSelect: () => send({ type: "track.add", kind: "audio" }) },
    { label: t("Vocal Track"), onSelect: () => send({ type: "track.add", kind: "vocal" }) },
    { label: t("Bus"), onSelect: () => send({ type: "track.add", kind: "bus" }) },
    { label: t("Reverb Bus"), onSelect: () => send({ type: "track.add", kind: "bus", effect: "reverb" }) },
    { label: t("Folder"), onSelect: () => send({ type: "track.add", kind: "folder" }) },
    { separator: true },
    ...instrumentPresets.filter((p) => !p.group).map((p) => ({
      label: t("Instrument: {name}", { name: p.name }),
      onSelect: () => send({ type: "track.add", kind: "instrument", preset: p.id }),
    })),
    { label: t("More Instruments…"), onSelect: actions.browseInstruments },
    ...(instrumentPlugins.length ? [{ separator: true as const }] : []),
    ...onePerPlugin(instrumentPlugins).map((p, _, listed) => ({
      label: pluginMenuName(p, listed, true),
      onSelect: () =>
        send({ type: "track.add", kind: "instrument", plugin: p.id }).then((r) => {
          if (!r.ok) onNotice(r.error);
        }),
    })),
    ...(trackTemplates.length ? [{ separator: true as const }] : []),
    ...trackTemplates.map((name) => ({
      label: t("Template: {name}", { name }),
      onSelect: () =>
        send({ type: "track.add", template: name }).then((r) => {
          if (!r.ok) onNotice(r.error);
        }),
    })),
    ...(trackTemplates.length ? [{ label: t("Track Templates…"), onSelect: () => setTrackTemplatesOpen(true) }] : []),
  ];

  const footerMenu = (e: React.MouseEvent<HTMLElement>) => {
    void refreshTrackTemplates();
    openContextMenu(e, t("Add track"), [{ label: t("Import…"), onSelect: onImport }, { separator: true }, ...addTrackItems()]);
  };

  /** The ruler's right-click menu. `time` is on the grid; `pointer` is where the pointer is. */
  const rulerMenu = (time: number, pointer: number): MenuItem[] => {
    const run = (command: Command) => () =>
      void send(command).then((r) => {
        if (!r.ok) onNotice(r.error);
      });
    const { range } = project;
    const bar = beatOfBar(grid, barAt(grid, beatAt(grid, pointer)).bar);
    const loopBar = async () => {
      const r = await send({ type: "transport.setRange", start: secondsAt(grid, bar), end: secondsAt(grid, bar + barAt(grid, bar).numerator) });
      if (!r.ok) onNotice(r.error);
      else if (!project.loop) await send({ type: "transport.setLoop", on: true });
    };
    return [
      {
        label: t("Play From Here"),
        onSelect: () => {
          seek(time);
          void send({ type: "transport.play" });
        },
      },
      { label: t("Add Marker Here"), onSelect: run({ type: "marker.add", beat: beatAt(grid, time) }) },
      { separator: true },
      { label: t("Loop This Bar"), onSelect: () => void loopBar() },
      ...(range
        ? [
            { label: project.loop ? t("Turn Looping Off") : t("Turn Looping On"), onSelect: run({ type: "transport.setLoop", on: !project.loop }) },
            { label: t("Remove Range"), onSelect: run({ type: "transport.setRange" }) },
          ]
        : []),
      { label: t("What's Causing This?…"), onSelect: () => askWhatCauses() },
      { separator: true },
      { label: t("End the Song Here"), disabled: time <= 0, onSelect: run({ type: "song.setEnd", time }) },
      ...(project.endAuto ? [] : [{ label: t("End After the Last Clip"), onSelect: run({ type: "song.setEnd", time: null }) }]),
    ];
  };

  /** A clip of the bar at `time`, on the song's tempo map. */
  const addClipAt = (trackId: string, time: number) => {
    const barBeat = beatOfBar(grid, barAt(grid, beatAt(grid, time)).bar);
    const start = secondsAt(grid, barBeat);
    send({ type: "clip.addMidi", trackId, start, length: secondsAt(grid, barBeat + barAt(grid, barBeat).numerator) - start }).then((r) => {
      if (r.ok) onSelect([r.id]);
      else onNotice(r.error);
    });
  };

  // ---- Drag to select --------------------------------------------------------
  const laneCoords = (e: React.PointerEvent, lanes: HTMLElement) => {
    const rect = lanes.getBoundingClientRect();
    return { x: e.clientX - rect.left, y: e.clientY - rect.top };
  };

  const clipsInBox = (m: Marquee) => {
    const [left, right] = [Math.min(m.x0, m.x1) / pxPerSecond, Math.max(m.x0, m.x1) / pxPerSecond];
    const [top, bottom] = [Math.min(m.y0, m.y1), Math.max(m.y0, m.y1)];
    const ids: string[] = [];
    tracks.forEach((t, i) => {
      if (rows.tops[i] + trackHeight <= top || rows.tops[i] >= bottom) return;
      for (const c of t.clips) if (c.start < right && c.start + c.length > left) ids.push(c.id);
    });
    return ids;
  };

  // ---- Drag and drop, from Explorer and from the browser panel -------------------------------------------------
  const dropTargetFrom = (e: React.DragEvent): DropTarget => {
    const el = scroller.current!;
    const rect = el.getBoundingClientRect();
    const x = e.clientX - rect.left + el.scrollLeft - HEADER_WIDTH;
    const y = e.clientY - rect.top + el.scrollTop - RULER_HEIGHT - TEMPO_HEIGHT;
    const trackIndex = trackIndexAt(rows.tops, rows.total, Math.max(0, y));
    return { trackIndex, time: e.altKey ? Math.max(0, x / pxPerSecond) : snap(x / pxPerSecond, step) };
  };

  const fromBrowser = (e: React.DragEvent) => (e.dataTransfer.types.includes(BROWSER_DRAG) ? draggedItem() : null);
  const hasFiles = (e: React.DragEvent) => e.dataTransfer.types.includes("Files");

  // The clips' handlers stay the same functions, so a clip is drawn again only when it changes.
  const clipHandlers = useSteady({
    snapMove,
    snapEdge,
    onPress: pressClip,
    onClick: (id: string) => onSelect([id]),
    onPreview: showPreview,
    onCommit: commit,
    onOpen: onOpenEditor,
    menuItems: clipMenu,
    onNotice,
  });

  // The master's open lanes, under the tracks.
  const master = masterOwner(project);
  const masterLanes = project.master.automation.lanes.filter((lane) => lane.shown);
  const lanesHeight = rows.total + masterLanes.length * AUTOMATION_HEIGHT;
  // Zooming and scrolling don't change the headers (faders, meters, menus): don't draw them again.
  const headers = useMemo(() => (
    <div className="arrange-headers" ref={headersRef} data-reordering={reorder !== null}>
      {tracks.map((track) => (
        <div
          key={track.id}
          className="track-rows"
          data-track={track.id}
          data-dragging={reorder?.id === track.id || (!!reorder && track.parent === reorder.id)}
        >
          <TrackHeader
            track={track}
            inputs={project.inputs}
            onNotice={onNotice}
            onChangeSound={actions.browseInstruments}
            onOpenClip={onOpenEditor}
            current={track.id === currentTrack}
            onChoose={onChooseTrack}
            all={project.tracks}
            onReorderStart={startReorder}
          />
          {track.automation.lanes
            .filter((lane) => lane.shown)
            .map((lane, i) => (
              <AutomationHeader key={lane.key} track={track} lane={lane} busNames={busNames} first={i === 0} onNotice={onNotice} />
            ))}
        </div>
      ))}
      {reorder?.lineY != null && <div className="track-drop-line" style={{ top: reorder.lineY }} aria-hidden="true" />}
      {masterLanes.length > 0 && (
        <div className="track-rows master-rows">
          {masterLanes.map((lane, i) => (
            <AutomationHeader key={lane.key} track={master} lane={lane} busNames={busNames} first={i === 0} onNotice={onNotice} />
          ))}
        </div>
      )}
    </div>
  ), [project, currentTrack, reorder, onNotice, onChooseTrack, onOpenEditor, actions.browseInstruments, currentLanguage()]);

  return (
    <div
      ref={scroller}
      className="arrange"
      onDragOver={(e) => {
        const item = fromBrowser(e);
        if (!hasFiles(e) && !item) return;
        e.preventDefault();
        e.dataTransfer.dropEffect = "copy";
        // An instrument makes its own track, wherever it's dropped.
        const target = item?.type === "instrument" ? { trackIndex: tracks.length, time: 0 } : dropTargetFrom(e);
        setDrop((d) => (d && d.trackIndex === target.trackIndex && d.time === target.time ? d : target));
      }}
      onDragLeave={(e) => {
        if (!e.currentTarget.contains(e.relatedTarget as Node)) setDrop(null);
      }}
      onDrop={(e) => {
        const item = fromBrowser(e);
        if (!hasFiles(e) && !item) return;
        e.preventDefault();
        const target = dropTargetFrom(e);
        setDrop(null);
        const trackId = tracks[target.trackIndex]?.id; // below the last track: new tracks
        if (item) return onDropItem(item, { trackId, time: target.time });
        if (!sendDroppedFiles(e.dataTransfer.files, { trackId, time: target.time }))
          onNotice(t("Drag and drop works in the app window. Use Import instead."));
      }}
    >
      <div
        className="arrange-grid"
        data-track-size={trackSize}
        style={
          {
            width: HEADER_WIDTH + contentWidth,
            gridTemplateColumns: `${HEADER_WIDTH}px ${contentWidth}px`,
            gridTemplateRows: `${RULER_HEIGHT}px ${TEMPO_HEIGHT}px ${lanesHeight}px minmax(${trackHeight * 2}px, 1fr)`,
            // A beat's width at the song's first tempo (tests read it; the lines come from the mask).
            "--beat-px": `${beatSeconds(grid) * pxPerSecond}px`,
            "--track-height": `${trackHeight}px`,
            "--header-width": `${HEADER_WIDTH}px`,
            "--ruler-height": `${RULER_HEIGHT}px`,
            "--tempo-lane-height": `${TEMPO_LANE_HEIGHT}px`,
            "--marker-lane-height": `${MARKER_LANE_HEIGHT}px`,
            "--meter-lane-height": `${METER_LANE_HEIGHT}px`,
          } as React.CSSProperties
        }
      >
        {/* The bar and beat lines, as a rule for the lanes alone: as variables on the grid, every step
            of a zoom would restyle everything inside it (headers, clips, menus). */}
        <style>{`.lane::before, .arrange-footer::before, .automation-lane::before { mask-image: ${mask.image}; mask-size: ${mask.size}; mask-position: ${mask.position}; }`}</style>
        {/* Opening + Track reads the track templates again (one may have been saved since). */}
        <div className="arrange-corner" onPointerDownCapture={() => void refreshTrackTemplates()}>
          <Menu
            label={t("Add track")}
            buttonClassName="add-track"
            buttonContent={
              <>
                <svg viewBox="0 0 12 12" aria-hidden="true">
                  <path d="M6 2v8M2 6h8" />
                </svg>
                {t("Track")}
              </>
            }
            items={addTrackItems()}
          />
          {trackTemplatesOpen && <TrackTemplatesDialog onClose={() => setTrackTemplatesOpen(false)} onNotice={onNotice} />}
          <Menu
            label={t("Track height")}
            title={t("Track height (Ctrl+Shift+scroll)")}
            buttonClassName="zoom-button track-height-button"
            buttonContent={
              <svg viewBox="0 0 12 12" aria-hidden="true">
                <path d="M2 2h8M2 10h8M6 4v4M4.6 5.2L6 3.8l1.4 1.4M4.6 6.8L6 8.2l1.4-1.4" />
              </svg>
            }
            items={[
              { label: t("Small Tracks"), checked: trackSize === "small", onSelect: () => setTrackSize("small") },
              { label: t("Medium Tracks"), checked: trackSize === "medium", onSelect: () => setTrackSize("medium") },
              { label: t("Large Tracks"), checked: trackSize === "large", onSelect: () => setTrackSize("large") },
            ]}
          />
          <div className="zoom-buttons" role="group" aria-label={t("Zoom")}>
            <button type="button" className="zoom-button" title={t("Zoom out (Ctrl+scroll)")} aria-label={t("Zoom out")} disabled={pxPerSecond <= MIN_PX_PER_SECOND} onClick={() => zoom("out")}>
              <svg viewBox="0 0 12 12" aria-hidden="true">
                <path d="M2.5 6h7" />
              </svg>
            </button>
            <button type="button" className="zoom-button zoom-fit" title={t("Show the whole song (Z)")} onClick={() => zoom("fit")}>
              {t("Fit")}
            </button>
            <button type="button" className="zoom-button" title={t("Zoom in (Ctrl+scroll)")} aria-label={t("Zoom in")} disabled={pxPerSecond >= MAX_PX_PER_SECOND} onClick={() => zoom("in")}>
              <svg viewBox="0 0 12 12" aria-hidden="true">
                <path d="M6 2.5v7M2.5 6h7" />
              </svg>
            </button>
          </div>
        </div>

        <div
          className="arrange-ruler"
          onContextMenu={(e) => {
            const x = Math.max(0, (e.clientX - e.currentTarget.getBoundingClientRect().left) / pxPerSecond);
            openContextMenu(e, t("Ruler"), rulerMenu(e.altKey ? x : snap(x, step), x));
          }}
        >
          <Ruler grid={grid} pxPerSecond={pxPerSecond} viewLeft={view.left} viewWidth={view.width} onSeek={seek} />
          <RangeBar range={project.range} loop={project.loop} punch={project.punch} grid={grid} pxPerSecond={pxPerSecond} step={step} onSeek={seek} onNotice={onNotice} />
          <EndMarker end={project.end} auto={project.endAuto} loop={project.loop} grid={grid} pxPerSecond={pxPerSecond} step={step} onSeek={seek} />
        </div>

        <div className="arrange-tempo-header">
          <div className="tempo-header-row" data-row="marker">
            <span>{t("Markers")}</span>
            <button
              type="button"
              className="tempo-add"
              title={t("Add a marker at the playhead (M, or double-click the marker lane)")}
              aria-label={t("Add a marker at the playhead")}
              onClick={() => addMarkerAtPlayhead(grid, onNotice)}
            >
              <svg viewBox="0 0 12 12" aria-hidden="true">
                <path d="M6 2v8M2 6h8" />
              </svg>
            </button>
          </div>
          <div className="tempo-header-row" data-row="tempo">
            <span>{t("Tempo")}</span>
            <button
              type="button"
              className="tempo-add"
              title={t("Add a tempo change at the playhead (or double-click the tempo lane)")}
              aria-label={t("Add a tempo change at the playhead")}
              onClick={() => addTempoAtPlayhead(grid, step, onNotice)}
            >
              <svg viewBox="0 0 12 12" aria-hidden="true">
                <path d="M6 2v8M2 6h8" />
              </svg>
            </button>
          </div>
          <div className="tempo-header-row" data-row="meter">
            <span>{t("Signature")}</span>
            <button
              type="button"
              className="tempo-add"
              title={t("Add a time signature change at the bar by the playhead (or double-click the signature lane)")}
              aria-label={t("Add a time signature change at the playhead")}
              onClick={() => addMeterAtPlayhead(grid, onNotice)}
            >
              <svg viewBox="0 0 12 12" aria-hidden="true">
                <path d="M6 2v8M2 6h8" />
              </svg>
            </button>
          </div>
        </div>
        <div className="arrange-tempo">
          <MarkerLane markers={project.markers ?? []} grid={grid} pxPerSecond={pxPerSecond} step={step} onSeek={seek} onNotice={onNotice} />
          <TempoLane grid={grid} pxPerSecond={pxPerSecond} step={step} onNotice={onNotice} />
          <MeterLane grid={grid} pxPerSecond={pxPerSecond} onNotice={onNotice} />
        </div>

        {headers}

        <div
          className="arrange-lanes"
          onPointerDown={(e) => {
            if (e.button !== 0) return;
            // Empty space moves the playhead; dragging from there draws a box that selects the
            // clips it touches (with Ctrl/Shift, adding to the selection).
            const add = e.ctrlKey || e.metaKey || e.shiftKey;
            if (!add) onSelect([]);
            const { x, y } = laneCoords(e, e.currentTarget);
            seek(e.altKey ? x / pxPerSecond : snap(x / pxPerSecond, step));
            setMarquee({ x0: x, y0: y, x1: x, y1: y, base: add ? selection : [], pointerId: e.pointerId, active: false });
          }}
          onPointerMove={(e) => {
            if (!marquee || e.pointerId !== marquee.pointerId || !(e.buttons & 1)) return;
            const { x, y } = laneCoords(e, e.currentTarget);
            const active = marquee.active || Math.hypot(x - marquee.x0, y - marquee.y0) >= 4;
            if (!active) return;
            // Capture only once it's a drag: capturing on press would take the double-click
            // (new clip on an instrument or vocal lane) away from the lane.
            if (!marquee.active) e.currentTarget.setPointerCapture(e.pointerId);
            const next = { ...marquee, x1: Math.max(0, x), y1: Math.max(0, y), active };
            setMarquee(next);
            onSelect([...new Set([...next.base, ...clipsInBox(next)])]);
          }}
          onPointerUp={() => setMarquee(null)}
          onPointerCancel={() => setMarquee(null)}
        >
          {tracks.map((track, trackIndex) => (
            <div key={track.id} className="track-rows">
            <div
              className="lane"
              data-drop={drop?.trackIndex === trackIndex}
              data-muted={track.mute}
              data-kind={track.kind}
              data-frozen={!!track.frozen}
              style={{ "--track-colour": track.colour } as React.CSSProperties}
              onContextMenu={(e) => {
                if (e.target !== e.currentTarget) return; // a clip has its own
                const x = (e.clientX - e.currentTarget.getBoundingClientRect().left) / pxPerSecond;
                openContextMenu(e, t("Track {name}", { name: track.name }), laneMenu(track, e.altKey ? x : snap(x, step), x));
              }}
              onDoubleClick={(e) => {
                // Instrument and vocal tracks: double-click empty space for a one-bar clip there.
                if ((track.kind !== "instrument" && track.kind !== "vocal") || e.target !== e.currentTarget) return;
                const x = e.clientX - e.currentTarget.getBoundingClientRect().left;
                addClipAt(track.id, x / pxPerSecond);
              }}
            >
              {track.kind === "bus" && (
                <span className="lane-note">{t("Bus · tracks send here from the mixer (X)")}</span>
              )}
              {track.kind === "folder" && (
                <FolderOverview
                  inside={project.tracks.filter((t) => t.parent === track.id)}
                  pxPerSecond={pxPerSecond}
                  viewLeft={view.left}
                  viewWidth={view.width}
                />
              )}
              {(track.kind === "instrument" || track.kind === "vocal") && track.clips.length === 0 && (
                // An empty instrument or vocal track says what to do next: one click makes a clip
                // at the start and opens it in the piano roll.
                <button
                  type="button"
                  className="lane-placeholder"
                  style={{ width: Math.max(140, firstBars(4) * pxPerSecond) }}
                  onPointerDown={(e) => e.stopPropagation()}
                  onDoubleClick={(e) => e.stopPropagation()}
                  onClick={(e) => {
                    e.stopPropagation();
                    send({ type: "clip.addMidi", trackId: track.id, start: 0, length: firstBars(4) }).then((r) => {
                      if (!r.ok) return onNotice(r.error);
                      onSelect([r.id]);
                      onOpenEditor(r.id);
                    });
                  }}
                >
                  <span aria-hidden="true">+</span> {track.kind === "vocal" ? t("Add notes to sing") : t("Add a MIDI clip")}
                  {firstBars(4) * pxPerSecond >= 380 && (
                    // Only when there's room (zoomed out, the ghost clip is short).
                    <span className="lane-placeholder-hint">{t("or double-click anywhere on the track")}</span>
                  )}
                </button>
              )}
              {track.clips.map((clip) => (
                <Clip
                  key={`${clip.id} ${trackHeight}`}
                  clip={clip}
                  trackHeight={trackHeight}
                  trackIndex={trackIndex}
                  trackTops={rows.tops}
                  colour={track.colour}
                  pxPerSecond={pxPerSecond}
                  grid={grid}
                  vocal={track.kind === "vocal"}
                  vocalView={track.vocal?.view}
                  silent={track.vocal?.silent}
                  selected={selected.has(clip.id)}
                  preview={previews[clip.id] ?? null}
                  viewLeft={view.left}
                  viewWidth={view.width}
                  rowInSight={!!previews[clip.id] || (rows.tops[trackIndex] < view.bottom && rows.tops[trackIndex] + trackHeight > view.top)}
                  language={currentLanguage()}
                  {...clipHandlers}
                />
              ))}
              {track.kind === "audio" && track.armed && (
                <LiveTake trackId={track.id} pxPerSecond={pxPerSecond} loopRange={project.loop ? project.range : null} />
              )}
            </div>
            {track.automation.lanes
              .filter((lane) => lane.shown)
              .map((lane) => (
                <AutomationLane
                  key={lane.key}
                  lane={lane}
                  colour={track.colour}
                  pxPerSecond={pxPerSecond}
                  step={step}
                  viewLeft={view.left}
                  viewWidth={view.width}
                  onNotice={onNotice}
                />
              ))}
            </div>
          ))}
          {masterLanes.length > 0 && (
            <div className="track-rows master-rows">
              {masterLanes.map((lane) => (
                <AutomationLane
                  key={lane.key}
                  lane={lane}
                  colour={master.colour}
                  pxPerSecond={pxPerSecond}
                  step={step}
                  viewLeft={view.left}
                  viewWidth={view.width}
                  onNotice={onNotice}
                />
              ))}
            </div>
          )}
          {marquee?.active && (
            <div
              className="marquee"
              style={{
                left: Math.min(marquee.x0, marquee.x1),
                top: Math.min(marquee.y0, marquee.y1),
                width: Math.abs(marquee.x1 - marquee.x0),
                height: Math.abs(marquee.y1 - marquee.y0),
              }}
              aria-hidden="true"
            />
          )}
        </div>

        <div className="arrange-footer-header" />
        <div className="arrange-footer" data-drop={drop?.trackIndex === tracks.length} onContextMenu={footerMenu} onDoubleClick={tracks.length ? footerMenu : undefined}>
          {tracks.length === 0 ? (
            <div className="empty-song-place" style={{ left: Math.max(0, view.left), width: view.width > 0 ? view.width : undefined }}>
              <EmptySong presets={instrumentPresets} onImport={onImport} onOpen={onOpenSong} onOpenRecent={onOpenRecent} onTemplate={onStartFromTemplate} onNotice={onNotice} />
            </div>
          ) : (
            <p className="drop-hint" style={{ left: Math.max(0, view.left) + 16 }}>
              {t("Drop audio here to add tracks · double-click an instrument or vocal track to add a clip · drag a clip's edge to resize it")}
            </p>
          )}
        </div>

        <div className="arrange-overlay">
          {tracks.length > 0 && <PastEnd end={project.end} pxPerSecond={pxPerSecond} width={contentWidth} />}
          <RangeShade range={project.range} loop={project.loop} punch={project.punch} pxPerSecond={pxPerSecond} />
          {drop && draggedItem()?.type !== "instrument" && draggedItem()?.type !== "effect" && <div className="drop-line" style={{ transform: `translateX(${drop.time * pxPerSecond}px)` }} />}
          <Playhead pxPerSecond={pxPerSecond} scroller={scroller} headerWidth={HEADER_WIDTH} />
        </div>
      </div>
    </div>
  );
}

/** A folder's lane: its tracks' clips as thin bars, one row per track, in each track's colour (it
    holds no clips of its own). Only what's on screen is drawn. */
function FolderOverview({ inside, pxPerSecond, viewLeft, viewWidth }: {
  inside: ProjectState["tracks"];
  pxPerSecond: number;
  viewLeft: number;
  viewWidth: number;
}) {
  if (inside.length === 0) return <span className="lane-note">{t("Empty folder · drag tracks onto it, or use a track's colour bar")}</span>;
  const from = viewLeft / pxPerSecond - 1;
  const to = (viewLeft + viewWidth) / pxPerSecond + 1;
  return (
    <div className="folder-overview" style={{ "--rows": inside.length } as React.CSSProperties} aria-hidden="true">
      {inside.map((t, row) =>
        t.clips
          .filter((c) => c.start < to && c.start + c.length > from)
          .map((c) => (
            <span
              key={c.id}
              className="folder-overview-clip"
              style={{ left: c.start * pxPerSecond, width: Math.max(2, c.length * pxPerSecond), "--row": row, "--clip-colour": t.colour } as React.CSSProperties}
            />
          )),
      )}
    </div>
  );
}
