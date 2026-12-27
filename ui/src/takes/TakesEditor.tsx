import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { openContextMenu } from "../components/ContextMenu";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { CompSegment, ProjectState, TakesClipState, TakeState, TrackState } from "../bridge/protocol";
import { drawPeaksSpan, loadPeaks, prepareCanvas, type Peaks } from "../arrange/peaks";
import { barLines, meterSegments, shortestBeatSeconds, type Grid } from "../arrange/time";
import { EditorPlayhead } from "../pianoroll/EditorPlayhead";
import { transport } from "../state/transport";
import { segmentAt, swipe } from "./comp";
import "../pianoroll/pianoroll.css";
import { HelpButton } from "../help/HelpButton";
import "./takes.css";

type Props = {
  project: ProjectState;
  clipId: string;
  onClose: () => void;
  onNotice: (message: string) => void;
  expanded: boolean;
  onToggleExpanded: () => void;
};

const NAME_WIDTH = 140;  // take names, sticky on the left
const RULER_HEIGHT = 22;
const COMP_HEIGHT = 52;
const LANE_HEIGHT = 44;
const DRAG_PX = 3;       // movement before a press on a take becomes a swipe
const SEAM_PX = 5;       // grab zone around a join in the comp lane
const PADDING_SECONDS = 0.5;

/** The Takes editor: a take folder's comp on top, its takes below (newest first). Swipe across a
    take to make it play there; click a take to use it for the phrase under the pointer; drag a
    join in the comp to move it. Docked under the arrangement like the piano roll. */
export function TakesEditor(props: Props) {
  const { project, clipId, onClose } = props;
  const found = useMemo(() => {
    for (const track of project.tracks)
      for (const clip of track.clips) if (clip.id === clipId && clip.kind === "takes") return { track, clip };
    return null;
  }, [project, clipId]);

  // Flattened, deleted or undone away: nothing to edit.
  useEffect(() => {
    if (!found) onClose();
  }, [found, onClose]);

  if (!found) return null;
  return <Editor key={clipId} {...props} track={found.track} folder={found.clip} />;
}

type Drag =
  | { kind: "swipe"; take: number; t0: number; x0: number; moved: boolean; from: number; to: number }
  | { kind: "seam"; left: number; right: number; join: number; moved: boolean; t: number };

function Editor({ project, track, folder, onClose, onNotice, expanded, onToggleExpanded }: Omit<Props, "clipId"> & { track: TrackState; folder: TakesClipState }) {
  const scroller = useRef<HTMLDivElement>(null);
  const content = useRef<HTMLDivElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  const drag = useRef<Drag | null>(null);
  const [preview, setPreview] = useState<CompSegment[] | null>(null);
  const [pxPerSecond, setPxPerSecond] = useState<number | null>(null);
  const [view, setView] = useState({ left: 0, width: 600 });
  const [peaks, setPeaks] = useState<Record<number, Peaks>>({});
  const zoomAnchor = useRef<{ time: number; screenX: number } | null>(null);

  const reach = { start: folder.start - folder.offset, end: folder.start - folder.offset + folder.sourceLength };
  const viewStart = Math.max(0, Math.min(reach.start, folder.start) - PADDING_SECONDS);
  const viewEnd = Math.max(reach.end, folder.start + folder.length) + PADDING_SECONDS;
  const span = { start: folder.start, end: folder.start + folder.length };
  const lanes = useMemo(() => [...folder.takes].reverse(), [folder.takes]);
  const comp = preview ?? folder.comp;

  // Fit the folder to the panel when it opens.
  useLayoutEffect(() => {
    const el = scroller.current;
    if (el && pxPerSecond === null)
      setPxPerSecond(Math.min(1200, Math.max(4, (el.clientWidth - NAME_WIDTH - 24) / (viewEnd - viewStart))));
  }, [pxPerSecond, viewEnd, viewStart]);

  const pps = pxPerSecond ?? 64;
  const xOf = useCallback((t: number) => NAME_WIDTH + (t - viewStart) * pps, [viewStart, pps]);
  const width = NAME_WIDTH + (viewEnd - viewStart) * pps;
  const height = RULER_HEIGHT + COMP_HEIGHT + LANE_HEIGHT * lanes.length;

  // A new folder state means the engine applied (or refused) the edit: drop the preview.
  useEffect(() => setPreview(null), [folder]);

  // Waveforms of every take.
  const peakKeys = folder.takes.map((t) => `${t.id}:${t.peaks.key}:${t.peaks.ready}`).join(",");
  useEffect(() => {
    let cancelled = false;
    for (const take of folder.takes) {
      if (!take.peaks.ready) continue;
      loadPeaks(take.peaks.key).then((p) => {
        if (!cancelled && p) setPeaks((all) => (all[take.id] === p ? all : { ...all, [take.id]: p }));
      });
    }
    return () => {
      cancelled = true;
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [peakKeys]);

  // The visible part, so only that is drawn (canvases have a size limit).
  useEffect(() => {
    const el = scroller.current!;
    let frame = 0;
    const measure = () => {
      frame = 0;
      setView({ left: el.scrollLeft, width: Math.max(1, el.clientWidth - NAME_WIDTH) });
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

  // Ctrl + wheel zooms around the pointer.
  useEffect(() => {
    const el = scroller.current!;
    const onWheel = (e: WheelEvent) => {
      if (!e.ctrlKey) return;
      e.preventDefault();
      const screenX = e.clientX - el.getBoundingClientRect().left - NAME_WIDTH;
      setPxPerSecond((current) => {
        const before = current ?? 64;
        const next = Math.min(1200, Math.max(4, before * Math.exp(-e.deltaY * 0.0015)));
        zoomAnchor.current = { time: (el.scrollLeft + screenX) / before, screenX };
        return next;
      });
    };
    el.addEventListener("wheel", onWheel, { passive: false });
    return () => el.removeEventListener("wheel", onWheel);
  }, []);

  useLayoutEffect(() => {
    const anchor = zoomAnchor.current;
    if (!anchor || !scroller.current) return;
    zoomAnchor.current = null;
    scroller.current.scrollLeft = Math.max(0, anchor.time * pps - anchor.screenX);
  }, [pps]);

  // Esc closes.
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Escape" && !(e.target instanceof HTMLInputElement)) onClose();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [onClose]);

  // Draw the comp and the takes into one canvas over the visible part.
  useEffect(() => {
    const c = canvas.current;
    if (!c) return;
    const g = prepareCanvas(c);
    if (!g) return;
    const dpr = window.devicePixelRatio || 1;
    const used = withAlpha(track.colour, 0.42);
    const unused = withAlpha(track.colour, 0.1);
    const x = (t: number) => ((t - viewStart) * pps - view.left) * dpr;
    const rows = (top: number, h: number) => [top * dpr, h * dpr] as const;

    const drawTake = (take: TakeState, from: number, to: number, top: number, h: number, colour: string) => {
      const p = peaks[take.id];
      const a = Math.max(from, take.start);
      const b = Math.min(to, take.end);
      if (!p || b <= a) return;
      g.save();
      g.beginPath();
      g.rect(x(a), top, x(b) - x(a), h);
      g.clip();
      // drawPeaksSpan fills the canvas height: scale that into this row.
      g.translate(0, top);
      g.scale(1, h / g.canvas.height);
      const speed = take.speed ?? 1; // a stretched clip folded into takes
      drawPeaksSpan(g, p, (take.offset + (a - take.start)) * speed, (take.offset + (b - take.start)) * speed, x(a), x(b), colour);
      g.restore();
    };

    // Comp lane: each segment in its take's waveform, with a seam at each join.
    const [compTop, compH] = rows(0, COMP_HEIGHT);
    for (const s of comp) {
      if (s.take < 0) continue;
      const take = folder.takes.find((t) => t.id === s.take);
      if (!take) continue;
      g.fillStyle = used;
      g.fillRect(x(s.start), compTop + 4 * dpr, x(s.end) - x(s.start), compH - 8 * dpr);
      drawTake(take, s.start, s.end, compTop + 4 * dpr, compH - 8 * dpr, "rgb(255 255 255 / 0.78)");
      g.fillStyle = "rgb(255 255 255 / 0.5)";
      g.fillRect(x(s.start), compTop + 4 * dpr, dpr, compH - 8 * dpr);
      if (x(s.end) - x(s.start) > 44 * dpr) {
        g.font = `${10 * dpr}px system-ui, sans-serif`;
        g.fillStyle = "rgb(255 255 255 / 0.85)";
        g.fillText(take.name, x(s.start) + 4 * dpr, compTop + 15 * dpr);
      }
    }

    // Take lanes: the take's audio, bright where the comp plays it.
    lanes.forEach((take, i) => {
      const [top, h] = rows(COMP_HEIGHT + i * LANE_HEIGHT, LANE_HEIGHT);
      g.fillStyle = unused;
      g.fillRect(x(take.start), top + 3 * dpr, x(take.end) - x(take.start), h - 6 * dpr);
      drawTake(take, take.start, take.end, top + 3 * dpr, h - 6 * dpr, "rgb(255 255 255 / 0.3)");
      for (const s of comp) {
        if (s.take !== take.id) continue;
        g.fillStyle = used;
        g.fillRect(x(s.start), top + 3 * dpr, x(s.end) - x(s.start), h - 6 * dpr);
        drawTake(take, s.start, s.end, top + 3 * dpr, h - 6 * dpr, "rgb(255 255 255 / 0.85)");
      }
    });

    // Outside the folder: it doesn't play.
    g.fillStyle = "rgb(0 0 0 / 0.45)";
    g.fillRect(0, 0, Math.max(0, x(span.start)), g.canvas.height);
    g.fillRect(x(span.end), 0, g.canvas.width, g.canvas.height);
  }, [comp, lanes, peaks, pps, view, viewStart, folder.takes, span.start, span.end, track.colour]);

  const timeAt = (clientX: number) => {
    const rect = content.current!.getBoundingClientRect();
    return viewStart + (clientX - rect.left - NAME_WIDTH) / pps;
  };

  const seek = (time: number) => {
    const t = Math.max(0, time);
    transport.setLocal({ position: t });
    send({ type: "transport.seek", time: t });
  };

  const commit = async (take: number, from: number, to: number) => {
    const reply = await send({ type: "takes.comp", id: folder.id, take, from, to });
    if (!reply.ok) {
      setPreview(null);
      onNotice(reply.error);
    }
  };

  const takeAll = (take: TakeState) => commit(take.id, take.start, take.end);

  /** A join in the comp lane under the pointer: two touching segments that both play a take. */
  const seamAt = (t: number) => {
    for (let i = 0; i + 1 < folder.comp.length; i++) {
      const [a, b] = [folder.comp[i], folder.comp[i + 1]];
      if (a.take >= 0 && b.take >= 0 && Math.abs((t - a.end) * pps) <= SEAM_PX) return { left: a.take, right: b.take, join: a.end };
    }
    return null;
  };

  const seamPreview = (d: Extract<Drag, { kind: "seam" }>) =>
    d.t > d.join
      ? swipe(span, folder.takes, folder.comp, d.left, d.join, d.t)
      : swipe(span, folder.takes, folder.comp, d.right, d.t, d.join);

  const pressLane = (e: React.PointerEvent, take: TakeState) => {
    if (e.button !== 0) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    const t = timeAt(e.clientX);
    drag.current = { kind: "swipe", take: take.id, t0: t, x0: e.clientX, moved: false, from: t, to: t };
  };

  const moveDrag = (e: React.PointerEvent) => {
    const d = drag.current;
    if (!d) return;
    const t = timeAt(e.clientX);
    if (d.kind === "swipe") {
      if (!d.moved && Math.abs(e.clientX - d.x0) < DRAG_PX) return;
      d.moved = true;
      d.from = Math.min(d.t0, t);
      d.to = Math.max(d.t0, t);
      setPreview(swipe(span, folder.takes, folder.comp, d.take, d.from, d.to));
    } else {
      d.moved = true;
      d.t = Math.min(span.end, Math.max(span.start, t));
      setPreview(seamPreview(d));
    }
  };

  const endDrag = () => {
    const d = drag.current;
    drag.current = null;
    if (!d) return;
    if (d.kind === "seam") {
      if (!d.moved || Math.abs(d.t - d.join) < 1e-4) return setPreview(null);
      if (d.t > d.join) void commit(d.left, d.join, d.t);
      else void commit(d.right, d.t, d.join);
      return;
    }
    if (d.moved) return void commit(d.take, d.from, d.to);
    // A click: this take for the phrase (comp segment) under the pointer.
    const under = segmentAt(folder.comp, d.t0);
    if (under && under.take !== d.take) void commit(d.take, under.start, under.end);
  };

  // Ruler: bar numbers; click or drag to move the playhead.
  // Bars on the song's tempo map; every Nth when zoomed out (at its fastest tempo, so labels never collide).
  const grid: Grid = { bpm: project.bpm, timeSignature: project.timeSignature, tempos: project.tempos, meters: project.timeSignatures };
  const beatsPerBar = Math.min(...meterSegments(grid).map((m) => m.numerator));
  let every = 1;
  while (shortestBeatSeconds(grid) * beatsPerBar * every * pps < 40) every *= 2;
  // 0-based bar numbers, as this ruler always drew them (+1 where shown).
  const marks = barLines(grid, Math.max(0, viewStart), viewEnd, every).map((line) => ({ bar: line.bar - 1, time: line.time }));

  const playing = new Set(folder.comp.map((s) => s.take));

  const remove = (take: TakeState) => send({ type: "takes.removeTake", id: folder.id, take: take.id }).then((r) => !r.ok && onNotice(r.error));
  const toNewTrack = (take: TakeState) => send({ type: "takes.toNewTrack", id: folder.id, take: take.id }).then((r) => !r.ok && onNotice(r.error));
  const takeMenu = (e: React.MouseEvent<HTMLElement>, take: TakeState) =>
    openContextMenu(e, take.name, [
      { label: t("Use all of {name}", { name: take.name }), onSelect: () => takeAll(take) },
      { label: t("Copy to a New Track"), onSelect: () => void toNewTrack(take) },
      { separator: true },
      { label: t("Delete {name} from the folder", { name: take.name }), onSelect: () => void remove(take) },
    ]);

  return (
    <section className="piano-roll takes-editor" aria-label={t("Takes of {name}", { name: folder.name })} style={{ "--track-colour": track.colour } as React.CSSProperties}>
      <header className="piano-roll-bar">
        <span className="piano-roll-swatch" aria-hidden="true" />
        <span className="piano-roll-title">
          {folder.name} <span>· {folder.takes.length} takes · {track.name}</span>
        </span>
        <span className="piano-roll-hint">
          {t("Drag across a take to use it there · click a take to use it for that phrase · drag a join in the comp to move it · click a take's name to use all of it")}
        </span>
        <button
          type="button"
          className="text-button"
          onClick={() => send({ type: "takes.flatten", id: folder.id }).then((r) => !r.ok && onNotice(r.error))}
          title={t("Turn the comp into ordinary clips and drop the other takes (their recordings stay in the song's audio folder)")}
        >
          {t("Flatten")}
        </button>
        <HelpButton topic="takes" />
        <button
          type="button"
          className="icon-button"
          aria-pressed={expanded}
          aria-label={expanded ? t("Show the arrangement again") : t("Expand the editor to the whole window")}
          title={expanded ? t("Restore (show the arrangement)") : t("Expand to the whole window")}
          onClick={onToggleExpanded}
        >
          <svg viewBox="0 0 16 16" aria-hidden="true">
            {expanded ? <path d="M6 2v4H2M10 14v-4h4M6 6L2 2M10 10l4 4" /> : <path d="M2 6V2h4M14 10v4h-4M2 2l4 4M14 14l-4-4" />}
          </svg>
        </button>
        <button type="button" className="icon-button" aria-label={t("Close the Takes editor (Esc)")} title={t("Close (Esc)")} onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
      </header>

      <div ref={scroller} className="piano-roll-scroll takes-scroll">
        <div ref={content} className="takes-content" style={{ width, height }}>
          <div
            className="pr-ruler takes-ruler"
            onPointerDown={(e) => {
              if (e.button !== 0) return;
              e.currentTarget.setPointerCapture(e.pointerId);
              seek(timeAt(e.clientX));
            }}
            onPointerMove={(e) => {
              if (e.currentTarget.hasPointerCapture(e.pointerId)) seek(timeAt(e.clientX));
            }}
          >
            {marks.map(({ bar: b, time }) => (
              <span key={b} style={{ transform: `translateX(${xOf(time)}px)` }}>
                {b + 1}
              </span>
            ))}
          </div>
          <div className="takes-corner" aria-hidden="true" />

          <canvas
            ref={canvas}
            className="takes-canvas"
            style={{ left: view.left + NAME_WIDTH, top: RULER_HEIGHT, width: view.width, height: height - RULER_HEIGHT }}
            aria-hidden="true"
          />

          <div className="takes-row" data-comp="true" style={{ top: RULER_HEIGHT, height: COMP_HEIGHT }}>
            <div className="takes-name">
              <span className="takes-name-label">{t("Comp")}</span>
            </div>
            <div
              className="takes-lane"
              aria-label={t("Comp: what plays. Drag a join between takes to move it.")}
              onPointerMove={(e) => {
                if (drag.current) return moveDrag(e);
                e.currentTarget.style.cursor = seamAt(timeAt(e.clientX)) ? "ew-resize" : "";
              }}
              onPointerDown={(e) => {
                if (e.button !== 0) return;
                const t = timeAt(e.clientX);
                const seam = seamAt(t);
                if (!seam) return seek(t);
                e.currentTarget.setPointerCapture(e.pointerId);
                drag.current = { kind: "seam", ...seam, moved: false, t };
              }}
              onPointerUp={endDrag}
              onPointerCancel={() => {
                drag.current = null;
                setPreview(null);
              }}
            />
          </div>

          {lanes.map((take, i) => (
            <div key={take.id} className="takes-row" onContextMenu={(e) => takeMenu(e, take)} style={{ top: RULER_HEIGHT + COMP_HEIGHT + i * LANE_HEIGHT, height: LANE_HEIGHT }} data-take={take.id}>
              <div className="takes-name">
                <button
                  type="button"
                  className="takes-name-button"
                  data-playing={playing.has(take.id)}
                  onClick={() => takeAll(take)}
                  title={t("Use all of {name}", { name: take.name })}
                >
                  {take.name}
                  {take.missing && " (missing file)"}
                </button>
                <button
                  type="button"
                  className="takes-remove"
                  aria-label={t("Copy {name} to a new track, to play along with the others", { name: take.name })}
                  title={t("Copy {name} to a new track, to play along with the others", { name: take.name })}
                  onClick={() => toNewTrack(take)}
                >
                  <svg viewBox="0 0 16 16" aria-hidden="true">
                    <path d="M3 4h10M3 8h5M11 7v7M7.5 10.5h7" />
                  </svg>
                </button>
                <button
                  type="button"
                  className="takes-remove"
                  aria-label={t("Delete {name} from the folder", { name: take.name })}
                  title={t("Delete {name} from the folder (its recording stays in the song's audio folder)", { name: take.name })}
                  onClick={() => remove(take)}
                >
                  <svg viewBox="0 0 16 16" aria-hidden="true">
                    <path d="M5 5l6 6M11 5l-6 6" />
                  </svg>
                </button>
              </div>
              <div
                className="takes-lane"
                aria-label={t("{name}: drag across it to use it there", { name: take.name })}
                onPointerDown={(e) => pressLane(e, take)}
                onPointerMove={moveDrag}
                onPointerUp={endDrag}
                onPointerCancel={() => {
                  drag.current = null;
                  setPreview(null);
                }}
              />
            </div>
          ))}

          <EditorPlayhead xOf={xOf} height={height} scroller={scroller} insetLeft={NAME_WIDTH} />
        </div>
      </div>
    </section>
  );
}

/** "#rrggbb" with an alpha, for the canvas. */
function withAlpha(hex: string, alpha: number) {
  const n = parseInt(hex.replace("#", ""), 16);
  return Number.isNaN(n) ? `rgb(120 140 200 / ${alpha})` : `rgb(${(n >> 16) & 255} ${(n >> 8) & 255} ${n & 255} / ${alpha})`;
}
