import { useRef, useState } from "react";
import { send } from "../bridge/client";
import type { AudioClipState, FadeCurve } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { Menu, type MenuItem } from "../components/Menu";
import { clampGain, fadeGain, formatDb, MAX_GAIN, MIN_GAIN } from "./fades";

const CURVES: { value: FadeCurve; label: string }[] = [
  { value: "linear", label: "Linear" },
  { value: "convex", label: "Convex (fast)" },
  { value: "concave", label: "Concave (slow)" },
  { value: "s", label: "S-curve" },
];

type Props = {
  clip: AudioClipState;
  /** The clip's drawn width in pixels (it follows a trim preview). */
  width: number;
  height: number;
  pxPerSecond: number;
  onNotice?: (message: string) => void;
};

/**
 * An audio clip's fades, gain and menu (arranging step 1):
 * - fade handles at the top corners: drag inwards for a longer fade (Alt: no snapping to 10 ms);
 * - the gain badge: drag up or down (Shift: finer), double-click to type, arrows step 0.5 dB;
 * - the clip menu: fade curves, Normalize, Reverse, Follow Tempo and the clip's own tempo, reset
 *   gain, remove fades. A clip that follows the tempo shows its own tempo in a badge.
 */
export function ClipAudioTools({ clip, width, height, pxPerSecond, onNotice }: Props) {
  const [fadePreview, setFadePreview] = useState<{ edge: "in" | "out"; seconds: number } | null>(null);
  const [gainPreview, setGainPreview] = useState<number | null>(null);
  const [typing, setTyping] = useState(false);
  const [askingTempo, setAskingTempo] = useState(false);
  const fadeDrag = useRef<{ edge: "in" | "out"; startX: number; startSeconds: number; moved: boolean } | null>(null);
  const gainDrag = useRef<{ startY: number; startDb: number; moved: boolean } | null>(null);

  const report = (reply: { ok: boolean; error?: string }) => {
    if (!reply.ok && reply.error) onNotice?.(reply.error);
  };

  const setFades = (patch: { fadeIn?: number; fadeOut?: number; fadeInCurve?: FadeCurve; fadeOutCurve?: FadeCurve }, action?: string) =>
    send({ type: "clip.setFades", id: clip.id, ...patch, action }).then(report);
  const setGain = (gainDb: number) => send({ type: "clip.setGain", id: clip.id, gainDb: clampGain(gainDb) }).then(report);

  const fadeIn = fadePreview?.edge === "in" ? fadePreview.seconds : clip.fadeIn;
  const fadeOut = fadePreview?.edge === "out" ? fadePreview.seconds : clip.fadeOut;
  // What plays (a crossfade over an overlap can be longer than the user's fade).
  const shownIn = fadePreview?.edge === "in" ? fadeIn : Math.max(fadeIn, clip.playedFadeIn);
  const shownOut = fadePreview?.edge === "out" ? fadeOut : Math.max(fadeOut, clip.playedFadeOut);
  const gainDb = gainPreview ?? clip.gainDb;

  const fadePath = (seconds: number, curve: FadeCurve, edge: "in" | "out") => {
    const w = Math.min(width, seconds * pxPerSecond);
    if (w < 1) return null;
    const steps = Math.max(2, Math.min(48, Math.round(w / 3)));
    const points: string[] = [];
    for (let i = 0; i <= steps; i++) {
      const a = i / steps;
      const x = edge === "in" ? a * w : width - w + a * w;
      const gain = edge === "in" ? fadeGain(curve, a) : fadeGain(curve, 1 - a);
      points.push(`${x.toFixed(1)},${((1 - gain) * height).toFixed(1)}`);
    }
    const corner = edge === "in" ? `0,0` : `${width},0`;
    return { line: `M${points.join(" L")}`, area: `M${corner} L${points.join(" L")} Z` };
  };

  const inPath = fadePath(shownIn, clip.fadeInCurve, "in");
  const outPath = fadePath(shownOut, clip.fadeOutCurve, "out");

  const fadeFromPointer = (e: React.PointerEvent, d: NonNullable<typeof fadeDrag.current>) => {
    const dx = (e.clientX - d.startX) / pxPerSecond;
    const raw = d.edge === "in" ? d.startSeconds + dx : d.startSeconds - dx;
    const seconds = Math.min(clip.length, Math.max(0, raw));
    return e.altKey ? seconds : Math.round(seconds * 100) / 100;
  };

  const fadeHandle = (edge: "in" | "out") => {
    const seconds = edge === "in" ? fadeIn : fadeOut;
    const x = Math.min(width, seconds * pxPerSecond);
    const label = edge === "in" ? "Fade in" : "Fade out";
    const step = (e: React.KeyboardEvent) => {
      const delta = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0;
      if (!delta) return;
      e.preventDefault();
      e.stopPropagation();
      const amount = (e.shiftKey ? 0.1 : 0.01) * (edge === "in" ? delta : -delta);
      const next = Math.min(clip.length, Math.max(0, Math.round((seconds + amount) * 1000) / 1000));
      void setFades(edge === "in" ? { fadeIn: next } : { fadeOut: next });
    };
    return (
      <span
        className="clip-fade-handle"
        data-edge={edge}
        data-active={seconds > 0}
        role="slider"
        tabIndex={0}
        aria-label={label}
        aria-valuemin={0}
        aria-valuemax={Math.round(clip.length * 1000)}
        aria-valuenow={Math.round(seconds * 1000)}
        aria-valuetext={`${Math.round(seconds * 1000)} ms`}
        title={`${label}: ${Math.round(seconds * 1000)} ms (drag; its curve is in the clip's ▾ menu)`}
        style={edge === "in" ? { left: x } : { right: x }}
        onKeyDown={step}
        onPointerDown={(e) => {
          if (e.button !== 0) return;
          e.stopPropagation();
          e.currentTarget.setPointerCapture(e.pointerId);
          fadeDrag.current = { edge, startX: e.clientX, startSeconds: seconds, moved: false };
        }}
        onPointerMove={(e) => {
          const d = fadeDrag.current;
          if (!d) return;
          d.moved = d.moved || Math.abs(e.clientX - d.startX) >= 2;
          if (d.moved) setFadePreview({ edge, seconds: fadeFromPointer(e, d) });
        }}
        onPointerUp={(e) => {
          const d = fadeDrag.current;
          fadeDrag.current = null;
          if (!d?.moved) return setFadePreview(null);
          const next = fadeFromPointer(e, d);
          void setFades(edge === "in" ? { fadeIn: next } : { fadeOut: next }).then(() => setFadePreview(null));
        }}
        onPointerCancel={() => {
          fadeDrag.current = null;
          setFadePreview(null);
        }}
        onDoubleClick={(e) => e.stopPropagation()}
      />
    );
  };

  const items: MenuItem[] = [
    ...CURVES.map((c) => ({
      label: `Fade in: ${c.label}`,
      checked: clip.fadeInCurve === c.value,
      onSelect: () => void setFades({ fadeInCurve: c.value }, "Fade Curve"),
    })),
    { separator: true as const },
    ...CURVES.map((c) => ({
      label: `Fade out: ${c.label}`,
      checked: clip.fadeOutCurve === c.value,
      onSelect: () => void setFades({ fadeOutCurve: c.value }, "Fade Curve"),
    })),
    { separator: true as const },
    {
      label: "Normalize",
      onSelect: () =>
        void send({ type: "clip.normalize", id: clip.id }).then((r) => {
          if (r.ok) onNotice?.(`Normalized ${clip.name}: gain ${formatDb(r.gainDb)} (its peak was ${r.peakDb.toFixed(1)} dB).`);
          else report(r);
        }),
    },
    { label: "Reverse", checked: clip.reversed, onSelect: () => void send({ type: "clip.reverse", id: clip.id }).then(report) },
    {
      label: "Follow Tempo",
      checked: clip.followTempo,
      onSelect: () => void send({ type: "clip.setFollowTempo", id: clip.id, on: !clip.followTempo }).then(report),
    },
    { label: "Clip Tempo…", onSelect: () => setAskingTempo(true) },
    { label: "Reset Gain to 0 dB", disabled: clip.gainDb === 0, onSelect: () => void setGain(0) },
    {
      label: "Remove Fades",
      disabled: clip.fadeIn === 0 && clip.fadeOut === 0,
      onSelect: () => void setFades({ fadeIn: 0, fadeOut: 0 }, "Remove Fades"),
    },
  ];

  return (
    <>
      <svg className="clip-fades" width={width} height={height} aria-hidden="true">
        {inPath && <path className="clip-fade-area" d={inPath.area} />}
        {outPath && <path className="clip-fade-area" d={outPath.area} />}
        {inPath && <path className="clip-fade-line" d={inPath.line} />}
        {outPath && <path className="clip-fade-line" d={outPath.line} />}
      </svg>
      {fadeHandle("in")}
      {fadeHandle("out")}
      <span
        className="clip-tools"
        onPointerDown={(e) => e.stopPropagation()}
        onDoubleClick={(e) => e.stopPropagation()}
      >
        {typing ? (
          <input
            className="clip-gain-input"
            aria-label="Clip gain (dB)"
            defaultValue={clip.gainDb.toFixed(1)}
            autoFocus
            onFocus={(e) => e.currentTarget.select()}
            onKeyDown={(e) => {
              e.stopPropagation();
              if (e.key === "Escape") setTyping(false);
              if (e.key === "Enter") e.currentTarget.blur();
            }}
            onBlur={(e) => {
              const value = parseFloat(e.currentTarget.value.replace(",", "."));
              setTyping(false);
              if (Number.isFinite(value) && clampGain(value) !== clip.gainDb) void setGain(value);
            }}
          />
        ) : (
          <span
            className="clip-gain"
            data-set={gainDb !== 0}
            role="slider"
            tabIndex={0}
            aria-label="Clip gain"
            aria-valuemin={MIN_GAIN}
            aria-valuemax={MAX_GAIN}
            aria-valuenow={gainDb}
            aria-valuetext={formatDb(gainDb)}
            title="Clip gain: drag up or down (Shift: finer), double-click to type"
            onKeyDown={(e) => {
              const delta = e.key === "ArrowUp" ? 0.5 : e.key === "ArrowDown" ? -0.5 : 0;
              if (e.key === "Enter") {
                e.preventDefault();
                setTyping(true);
              }
              if (!delta) return;
              e.preventDefault();
              e.stopPropagation();
              void setGain(clip.gainDb + delta);
            }}
            onPointerDown={(e) => {
              if (e.button !== 0) return;
              e.currentTarget.setPointerCapture(e.pointerId);
              gainDrag.current = { startY: e.clientY, startDb: clip.gainDb, moved: false };
            }}
            onPointerMove={(e) => {
              const d = gainDrag.current;
              if (!d) return;
              d.moved = d.moved || Math.abs(e.clientY - d.startY) >= 2;
              if (d.moved) setGainPreview(clampGain(d.startDb + (d.startY - e.clientY) * (e.shiftKey ? 0.02 : 0.2)));
            }}
            onPointerUp={(e) => {
              const d = gainDrag.current;
              gainDrag.current = null;
              if (!d?.moved) return;
              const next = clampGain(d.startDb + (d.startY - e.clientY) * (e.shiftKey ? 0.02 : 0.2));
              void setGain(next).then(() => setGainPreview(null));
            }}
            onPointerCancel={() => {
              gainDrag.current = null;
              setGainPreview(null);
            }}
            onDoubleClick={() => setTyping(true)}
          >
            {formatDb(gainDb)}
          </span>
        )}
        <Menu label={`Clip ${clip.name} options`} items={items} buttonClassName="clip-menu-button" buttonContent={<span aria-hidden="true">▾</span>} />
      </span>
      {clip.followTempo && (
        <span className="clip-tempo" title={`Follows the song's tempo; played at ${formatBpm(clip.bpm)} BPM (Clip Tempo… to change)`}>
          {formatBpm(clip.bpm)} BPM
        </span>
      )}
      {askingTempo && <ClipTempoDialog clip={clip} onClose={() => setAskingTempo(false)} onNotice={onNotice} />}
    </>
  );
}

function formatBpm(bpm: number) {
  return Number.isInteger(Math.round(bpm * 100) / 100) ? String(Math.round(bpm)) : bpm.toFixed(2).replace(/0$/, "");
}

/** The clip's own tempo: the one its file was played at. Setting it makes the clip follow the song's tempo. */
function ClipTempoDialog({ clip, onClose, onNotice }: { clip: AudioClipState; onClose: () => void; onNotice?: (message: string) => void }) {
  const [text, setText] = useState(formatBpm(clip.bpm));
  const [error, setError] = useState<string | null>(null);

  const apply = async () => {
    const bpm = parseFloat(text.replace(",", "."));
    if (!Number.isFinite(bpm)) return setError("Type a tempo in BPM, like 120.");
    const reply = await send({ type: "clip.setFollowTempo", id: clip.id, bpm });
    if (!reply.ok) return setError(reply.error);
    onNotice?.(`${clip.name} follows the song's tempo, played at ${formatBpm(reply.bpm)} BPM.`);
    onClose();
  };

  return (
    <Dialog
      title="Clip Tempo"
      actions={[
        { label: "Cancel", onClick: onClose },
        { label: "Follow at This Tempo", kind: "primary", onClick: () => void apply() },
      ]}
      onCancel={onClose}
    >
      <label className="clip-tempo-field">
        <span>The tempo {clip.name} was played at (BPM)</span>
        <input
          autoFocus
          inputMode="decimal"
          value={text}
          onChange={(e) => {
            setText(e.target.value);
            setError(null);
          }}
          onKeyDown={(e) => {
            e.stopPropagation();
            if (e.key === "Enter") void apply();
          }}
        />
      </label>
      <p className="clip-tempo-note" role="status">
        {error ??
          (clip.fileBpm !== null
            ? `Its file says ${formatBpm(clip.fileBpm)} BPM.`
            : "The clip then follows the song's tempo: it plays faster or slower so its beats land on the song's.")}
      </p>
    </Dialog>
  );
}
