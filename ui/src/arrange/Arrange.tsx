import { useCallback, useEffect, useLayoutEffect, useRef, useState } from "react";
import { send, sendDroppedFiles } from "../bridge/client";
import type { InstrumentPreset, KnownPlugin, ProjectState } from "../bridge/protocol";
import { Menu } from "../components/Menu";
import { transport } from "../state/transport";
import { Clip, type ClipEdit } from "./Clip";
import {
  DEFAULT_PX_PER_SECOND,
  HEADER_WIDTH,
  MAX_PX_PER_SECOND,
  MIN_PX_PER_SECOND,
  RULER_HEIGHT,
  TRACK_HEIGHT,
} from "./layout";
import { Playhead } from "./Playhead";
import { Ruler } from "./Ruler";
import { barSeconds, beatSeconds, snap, snapStep } from "./time";
import { TrackHeader } from "./TrackHeader";
import "./arrange.css";

type Props = {
  project: ProjectState;
  selectedClipId: string | null;
  onSelectClip: (id: string | null) => void;
  onNotice: (message: string) => void;
  instrumentPresets: InstrumentPreset[];
  /** Third-party instruments (VST3) for the + Track menu. */
  instrumentPlugins: KnownPlugin[];
  onOpenEditor: (clipId: string) => void;
};

type DropTarget = { trackIndex: number; time: number };

export function Arrange({ project, selectedClipId, onSelectClip, onNotice, instrumentPresets, instrumentPlugins, onOpenEditor }: Props) {
  const scroller = useRef<HTMLDivElement>(null);
  const [pxPerSecond, setPxPerSecond] = useState(DEFAULT_PX_PER_SECOND);
  const [view, setView] = useState({ left: 0, width: 800 });
  const [preview, setPreview] = useState<ClipEdit | null>(null);
  const [drop, setDrop] = useState<DropTarget | null>(null);
  const zoomAnchor = useRef<{ time: number; screenX: number } | null>(null);

  const grid = { bpm: project.bpm, timeSignature: project.timeSignature };
  const tracks = project.tracks;
  const contentWidth = Math.max(view.width + 1, (project.length + 60) * pxPerSecond);

  // A new song state means the engine has applied (or rejected) the drag; drop the preview.
  useEffect(() => setPreview(null), [project]);

  // Track the visible range, so only on-screen waveforms and ruler marks are drawn.
  useEffect(() => {
    const el = scroller.current!;
    let frame = 0;
    const measure = () => {
      frame = 0;
      setView({ left: el.scrollLeft, width: el.clientWidth - HEADER_WIDTH });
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

  // Ctrl + wheel zooms around the pointer: the time under it stays under it.
  useEffect(() => {
    const el = scroller.current!;
    const onWheel = (e: WheelEvent) => {
      if (!e.ctrlKey) return;
      e.preventDefault();
      const screenX = e.clientX - el.getBoundingClientRect().left - HEADER_WIDTH;
      setPxPerSecond((pps) => {
        const next = Math.min(MAX_PX_PER_SECOND, Math.max(MIN_PX_PER_SECOND, pps * Math.exp(-e.deltaY * 0.0015)));
        zoomAnchor.current = { time: (el.scrollLeft + screenX) / pps, screenX };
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
    scroller.current.scrollLeft = Math.max(0, anchor.time * pxPerSecond - anchor.screenX);
  }, [pxPerSecond]);

  const step = snapStep(grid, pxPerSecond);
  const snapTo = useCallback((seconds: number, free: boolean) => (free ? Math.max(0, seconds) : snap(seconds, step)), [step]);

  const seek = (time: number) => {
    transport.setLocal({ position: time });
    send({ type: "transport.seek", time });
  };

  const commit = async (edit: ClipEdit, kind: "move" | "trim") => {
    setPreview(edit);
    const original = tracks.findIndex((t) => t.clips.some((c) => c.id === edit.clipId));
    const reply =
      kind === "move"
        ? await send({
            type: "clip.move",
            id: edit.clipId,
            start: edit.start,
            trackId: edit.trackIndex !== original ? tracks[edit.trackIndex]?.id : undefined,
          })
        : await send({ type: "clip.trim", id: edit.clipId, start: edit.start, length: edit.length, offset: edit.offset });
    if (!reply.ok) {
      setPreview(null);
      onNotice(reply.error);
    }
  };

  // ---- Drag and drop from Explorer -------------------------------------------------
  const dropTargetFrom = (e: React.DragEvent): DropTarget => {
    const el = scroller.current!;
    const rect = el.getBoundingClientRect();
    const x = e.clientX - rect.left + el.scrollLeft - HEADER_WIDTH;
    const y = e.clientY - rect.top + el.scrollTop - RULER_HEIGHT;
    const trackIndex = Math.max(0, Math.min(tracks.length, Math.floor(y / TRACK_HEIGHT)));
    return { trackIndex, time: e.altKey ? Math.max(0, x / pxPerSecond) : snap(x / pxPerSecond, step) };
  };

  const hasFiles = (e: React.DragEvent) => e.dataTransfer.types.includes("Files");

  const lanesHeight = tracks.length * TRACK_HEIGHT;

  return (
    <div
      ref={scroller}
      className="arrange"
      onDragOver={(e) => {
        if (!hasFiles(e)) return;
        e.preventDefault();
        e.dataTransfer.dropEffect = "copy";
        const target = dropTargetFrom(e);
        setDrop((d) => (d && d.trackIndex === target.trackIndex && d.time === target.time ? d : target));
      }}
      onDragLeave={(e) => {
        if (!e.currentTarget.contains(e.relatedTarget as Node)) setDrop(null);
      }}
      onDrop={(e) => {
        if (!hasFiles(e)) return;
        e.preventDefault();
        const target = dropTargetFrom(e);
        setDrop(null);
        const trackId = tracks[target.trackIndex]?.id; // below the last track: new tracks
        if (!sendDroppedFiles(e.dataTransfer.files, { trackId, time: target.time }))
          onNotice("Drag and drop works in the app window. Use Import instead.");
      }}
    >
      <div
        className="arrange-grid"
        style={
          {
            width: HEADER_WIDTH + contentWidth,
            gridTemplateColumns: `${HEADER_WIDTH}px ${contentWidth}px`,
            gridTemplateRows: `${RULER_HEIGHT}px ${lanesHeight}px minmax(${TRACK_HEIGHT * 2}px, 1fr)`,
            "--beat-px": `${beatSeconds(grid) * pxPerSecond}px`,
            "--bar-px": `${barSeconds(grid) * pxPerSecond}px`,
            "--track-height": `${TRACK_HEIGHT}px`,
            "--header-width": `${HEADER_WIDTH}px`,
          } as React.CSSProperties
        }
      >
        <div className="arrange-corner">
          <Menu
            label="Add track"
            buttonClassName="add-track"
            buttonContent={
              <>
                <svg viewBox="0 0 12 12" aria-hidden="true">
                  <path d="M6 2v8M2 6h8" />
                </svg>
                Track
              </>
            }
            items={[
              { label: "Audio Track", onSelect: () => send({ type: "track.add", kind: "audio" }) },
              { label: "Bus", onSelect: () => send({ type: "track.add", kind: "bus" }) },
              { label: "Reverb Bus", onSelect: () => send({ type: "track.add", kind: "bus", effect: "reverb" }) },
              { separator: true },
              ...instrumentPresets.map((p) => ({
                label: `Instrument: ${p.name}`,
                onSelect: () => send({ type: "track.add", kind: "instrument", preset: p.id }),
              })),
              ...(instrumentPlugins.length ? [{ separator: true as const }] : []),
              ...instrumentPlugins.map((p) => ({
                label: `${p.name} (${p.vendor || p.format})`,
                onSelect: () =>
                  send({ type: "track.add", kind: "instrument", plugin: p.id }).then((r) => {
                    if (!r.ok) onNotice(r.error);
                  }),
              })),
            ]}
          />
        </div>

        <div className="arrange-ruler">
          <Ruler grid={grid} pxPerSecond={pxPerSecond} viewLeft={view.left} viewWidth={view.width} onSeek={seek} />
        </div>

        <div className="arrange-headers">
          {tracks.map((track) => (
            <TrackHeader key={track.id} track={track} />
          ))}
        </div>

        <div
          className="arrange-lanes"
          onPointerDown={(e) => {
            if (e.button !== 0) return;
            onSelectClip(null);
            const x = e.clientX - e.currentTarget.getBoundingClientRect().left;
            seek(e.altKey ? x / pxPerSecond : snap(x / pxPerSecond, step));
          }}
        >
          {tracks.map((track, trackIndex) => (
            <div
              key={track.id}
              className="lane"
              data-drop={drop?.trackIndex === trackIndex}
              data-muted={track.mute}
              data-kind={track.kind}
              style={{ "--track-colour": track.colour } as React.CSSProperties}
              onDoubleClick={(e) => {
                // Instrument tracks: double-click empty space for a one-bar MIDI clip there.
                if (track.kind !== "instrument" || e.target !== e.currentTarget) return;
                const x = e.clientX - e.currentTarget.getBoundingClientRect().left;
                const bar = barSeconds(grid);
                const start = Math.floor(x / pxPerSecond / bar) * bar;
                send({ type: "clip.addMidi", trackId: track.id, start, length: bar }).then((r) => {
                  if (r.ok) onSelectClip(r.id);
                  else onNotice(r.error);
                });
              }}
            >
              {track.kind === "bus" && (
                <span className="lane-note">Bus · tracks send here from the mixer (X)</span>
              )}
              {track.clips.map((clip) => (
                <Clip
                  key={clip.id}
                  clip={clip}
                  trackIndex={trackIndex}
                  trackCount={tracks.length}
                  colour={track.colour}
                  pxPerSecond={pxPerSecond}
                  secondsPerBeat={beatSeconds(grid)}
                  selected={clip.id === selectedClipId}
                  preview={preview?.clipId === clip.id ? preview : null}
                  viewLeft={view.left}
                  viewWidth={view.width}
                  snapTo={snapTo}
                  onSelect={onSelectClip}
                  onPreview={setPreview}
                  onCommit={commit}
                  onOpen={onOpenEditor}
                />
              ))}
            </div>
          ))}
        </div>

        <div className="arrange-footer-header" />
        <div className="arrange-footer" data-drop={drop?.trackIndex === tracks.length}>
          <p className="drop-hint" style={{ left: Math.max(0, view.left) + 16 }}>
            {tracks.length === 0
              ? "Drop audio files here, use Import (Ctrl+I), or add an instrument track with + Track"
              : "Drop audio here to add tracks · double-click an instrument track to add a MIDI clip"}
          </p>
        </div>

        <div className="arrange-overlay">
          {drop && <div className="drop-line" style={{ transform: `translateX(${drop.time * pxPerSecond}px)` }} />}
          <Playhead pxPerSecond={pxPerSecond} scroller={scroller} headerWidth={HEADER_WIDTH} />
        </div>
      </div>
    </div>
  );
}
