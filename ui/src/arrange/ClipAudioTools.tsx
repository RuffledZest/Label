import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { requestMissingFiles } from "../missing/missingFiles";
import { t } from "../i18n/i18n";
import type { AudioClipState, FadeCurve, StretchQuality } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { Menu, type MenuItem } from "../components/Menu";
import { clampGain, fadeGain, formatDb, MAX_GAIN, MIN_GAIN } from "./fades";
import { formatDetected } from "./TempoOffer";
import { TempoSteps } from "./TempoSteps";
import { askToQuantize } from "./quantizeAudio";

const CURVES: { value: FadeCurve; label: string }[] = [
  { value: "linear", label: "Linear" },
  { value: "convex", label: "Convex (fast)" },
  { value: "concave", label: "Concave (slow)" },
  { value: "s", label: "S-curve" },
];

type Props = {
  /** Filled with the clip's menu items, for its right-click menu. */
  toolsRef?: React.RefObject<MenuItem[]>;
  clip: AudioClipState;
  /** The clip's drawn width in pixels (it follows a trim preview). */
  width: number;
  height: number;
  pxPerSecond: number;
  onNotice?: (message: string) => void;
  /** Opens the clip's pitch view (its notes and pitch: Edit Pitch…). */
  onEditPitch?: (clipId: string) => void;
};

/**
 * An audio clip's fades, gain and menu (arranging step 1):
 * - fade handles at the top corners: drag inwards for a longer fade (Alt: no snapping to 10 ms);
 * - the gain badge: drag up or down (Shift: finer), double-click to type, arrows step 0.5 dB;
 * - the clip menu: fade curves, Normalize, Reverse, Follow Tempo and the clip's own tempo, Remove
 *   Warp Markers, Pitch and Speed, reset gain, remove fades. A badge shows the clip's own tempo when it follows the
 *   tempo, else its speed when it isn't 100%, and its pitch change.
 */
export function ClipAudioTools({ clip, width, height, pxPerSecond, onNotice, onEditPitch, toolsRef }: Props) {
  const [fadePreview, setFadePreview] = useState<{ edge: "in" | "out"; seconds: number } | null>(null);
  const [gainPreview, setGainPreview] = useState<number | null>(null);
  const [typing, setTyping] = useState(false);
  const [askingTempo, setAskingTempo] = useState(false);
  const [askingStretch, setAskingStretch] = useState(false);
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
    const label = edge === "in" ? t("Fade in") : t("Fade out");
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
        title={t("{edge}: {ms} ms (drag; its curve is in the clip's ▾ menu)", { edge: label, ms: Math.round(seconds * 1000) })}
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

  const curves: MenuItem[] = [
    ...CURVES.map((c) => ({
      label: t("Fade in: {curve}", { curve: t(c.label) }),
      checked: clip.fadeInCurve === c.value,
      onSelect: () => void setFades({ fadeInCurve: c.value }, "Fade Curve"),
    })),
    { separator: true as const },
    ...CURVES.map((c) => ({
      label: t("Fade out: {curve}", { curve: t(c.label) }),
      checked: clip.fadeOutCurve === c.value,
      onSelect: () => void setFades({ fadeOutCurve: c.value }, "Fade Curve"),
    })),
  ];
  const tools: MenuItem[] = [
    {
      label: t("Normalize"),
      onSelect: () =>
        void send({ type: "clip.normalize", id: clip.id }).then((r) => {
          if (r.ok) onNotice?.(t("Normalized {name}: gain {gain} (its peak was {peak} dB).", { name: clip.name, gain: formatDb(r.gainDb), peak: r.peakDb.toFixed(1) }));
          else report(r);
        }),
    },
    { label: t("Reverse"), checked: clip.reversed, onSelect: () => void send({ type: "clip.reverse", id: clip.id }).then(report) },
    {
      label: t("Follow Tempo"),
      checked: clip.followTempo,
      onSelect: () => void send({ type: "clip.setFollowTempo", id: clip.id, on: !clip.followTempo }).then(report),
    },
    ...(clip.missing ? [{ label: t("Find Missing Audio…"), onSelect: requestMissingFiles }] : []),
    { label: t("Clip Tempo…"), onSelect: () => setAskingTempo(true) },
    { label: t("Quantize Audio…"), disabled: clip.missing || !!clip.loop || clip.reversed, onSelect: () => askToQuantize([clip.id]) },
    {
      label: t("Remove Warp Markers"),
      disabled: clip.warp.length === 0,
      onSelect: () => void send({ type: "clip.warp", id: clip.id, clear: true }).then(report),
    },
    { label: t("Pitch and Speed…"), onSelect: () => setAskingStretch(true) },
    ...(onEditPitch ? [{ label: t("Edit Pitch…"), disabled: clip.missing, onSelect: () => onEditPitch(clip.id) }] : []),
    {
      label: t("Slice to Drum Pads"),
      disabled: clip.missing,
      onSelect: () =>
        void send({ type: "clip.slice", id: clip.id }).then((r) => {
          if (!r.ok) return report(r);
          onNotice?.(
            r.hits > r.slices
              ? t("{name} is on {count} drum pads of a new track, cut at the loudest of its {hits} hits. The clip is muted.", { name: clip.name, count: r.slices, hits: r.hits })
              : t("{name} is on {count} drum pads of a new track. The clip is muted.", { name: clip.name, count: r.slices }),
          );
        }),
    },
    ...([false, true] as const).map((vocal) => ({
      label: vocal ? t("Melody to Vocal Track") : t("Melody to Instrument Track"),
      disabled: clip.missing,
      onSelect: () => {
        onNotice?.(t("Listening for the melody in {name}…", { name: clip.name }));
        void send({ type: "clip.toNotes", id: clip.id, vocal }).then((r) => {
          if (!r.ok) return report(r);
          onNotice?.(
            r.notes === 1
              ? t("1 note from {name} is on a new track. The clip is muted.", { name: clip.name })
              : t("{count} notes from {name} are on a new track. The clip is muted.", { name: clip.name, count: r.notes }),
          );
        });
      },
    })),
    {
      label: t("Beat to Drum Track"),
      disabled: clip.missing,
      onSelect: () => {
        onNotice?.(t("Listening for the drums in {name}…", { name: clip.name }));
        void send({ type: "clip.toNotes", id: clip.id, drums: true }).then((r) => {
          if (!r.ok) return report(r);
          onNotice?.(
            r.notes === 1
              ? t("1 note from {name} is on a new track. The clip is muted.", { name: clip.name })
              : t("{count} notes from {name} are on a new track. The clip is muted.", { name: clip.name, count: r.notes }),
          );
        });
      },
    },
    { label: t("Reset Gain to 0 dB"), disabled: clip.gainDb === 0, onSelect: () => void setGain(0) },
    {
      label: t("Remove Fades"),
      disabled: clip.fadeIn === 0 && clip.fadeOut === 0,
      onSelect: () => void setFades({ fadeIn: 0, fadeOut: 0 }, "Remove Fades"),
    },
  ];
  // The clip's right-click menu has these too (the fades' curves stay in the ▾ menu).
  if (toolsRef) toolsRef.current = tools;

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
            aria-label={t("Clip gain (dB)")}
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
            aria-label={t("Clip gain")}
            aria-valuemin={MIN_GAIN}
            aria-valuemax={MAX_GAIN}
            aria-valuenow={gainDb}
            aria-valuetext={formatDb(gainDb)}
            title={t("Clip gain: drag up or down (Shift: finer), double-click to type")}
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
        <Menu label={t("Clip {name} options", { name: clip.name })} items={[...curves, { separator: true }, ...tools]} buttonClassName="clip-menu-button" buttonContent={<span aria-hidden="true">▾</span>} />
      </span>
      {badge(clip)}
      {askingTempo && <ClipTempoDialog clip={clip} onClose={() => setAskingTempo(false)} onNotice={onNotice} />}
      {askingStretch && <PitchSpeedDialog clip={clip} onClose={() => setAskingStretch(false)} onNotice={onNotice} />}
    </>
  );
}

/** The clip's own tempo when it follows the song's, else its speed when it isn't 100%; its pitch. */
function badge(clip: AudioClipState) {
  const ownSpeed = !clip.followTempo && Math.abs(clip.speed - 1) > 1e-6;
  const parts = [
    clip.followTempo ? `${formatBpm(clip.bpm)} BPM` : ownSpeed ? formatSpeed(clip.speed) : null,
    clip.pitch !== 0 ? formatPitch(clip.pitch) : null,
  ].filter((p) => p !== null);
  if (parts.length === 0) return null;
  const title = [
    clip.followTempo ? t("Follows the song's tempo; played at {bpm} BPM (Clip Tempo… to change)", { bpm: formatBpm(clip.bpm) }) : null,
    ownSpeed ? t("Plays at {speed} speed (Ctrl+drag an edge, or Pitch and Speed…)", { speed: formatSpeed(clip.speed) }) : null,
    clip.pitch !== 0 ? t("Pitched {pitch} (Pitch and Speed…)", { pitch: formatPitch(clip.pitch) }) : null,
  ]
    .filter((t) => t !== null)
    .join("; ");
  return (
    <span className="clip-tempo" title={title}>
      {parts.join(" · ")}
    </span>
  );
}

/** "+3 st", "-25 c", "+3 st 50 c": whole semitones and cents. */
export function formatPitch(pitch: number) {
  const total = Math.round(pitch * 100);
  if (total === 0) return "0 st";
  const sign = total < 0 ? "-" : "+";
  const st = Math.floor(Math.abs(total) / 100);
  const cents = Math.abs(total) % 100;
  return [st ? `${sign}${st} st` : null, cents ? `${st ? "" : sign}${cents} c` : null].filter(Boolean).join(" ");
}

export function formatSpeed(speed: number) {
  const pct = Math.round(speed * 1000) / 10;
  return `${Number.isInteger(pct) ? pct : pct.toFixed(1)}%`;
}

function formatBpm(bpm: number) {
  return Number.isInteger(Math.round(bpm * 100) / 100) ? String(Math.round(bpm)) : bpm.toFixed(2).replace(/0$/, "");
}

/** The clip's own tempo: the one its file was played at. Setting it makes the clip follow the song's tempo. */
function ClipTempoDialog({ clip, onClose, onNotice }: { clip: AudioClipState; onClose: () => void; onNotice?: (message: string) => void }) {
  const [text, setText] = useState(formatBpm(clip.bpm));
  // The tempo in the field unrounded, after "Use" or a ÷2/×2/... step (so steps chain exactly);
  // null once typed over.
  const [exact, setExact] = useState<number | null>(null);
  const [error, setError] = useState<string | null>(null);
  const typed = parseFloat(text.replace(",", "."));
  const fieldBpm = exact ?? (Number.isFinite(typed) ? typed : null);
  const choose = (bpm: number) => {
    setExact(bpm);
    setText(formatDetected(bpm));
    setError(null);
  };
  // What the file sounds like (time and pitch step 4), worked out in the background: undefined
  // while listening, null when no steady beat was found.
  const [detected, setDetected] = useState<number | null | undefined>(undefined);
  const [detectError, setDetectError] = useState<string | null>(null);

  useEffect(() => {
    let current = true;
    void send({ type: "clip.detectTempo", id: clip.id }).then((r) => {
      if (!current) return;
      if (r.ok) setDetected(r.bpm);
      else {
        setDetected(null);
        setDetectError(r.error);
      }
    });
    return () => {
      current = false;
    };
  }, [clip.id]);

  const apply = async () => {
    const bpm = fieldBpm;
    if (bpm === null) return setError(t("Type a tempo in BPM, like 120."));
    const reply = await send({ type: "clip.setFollowTempo", id: clip.id, bpm });
    if (!reply.ok) return setError(reply.error);
    onNotice?.(t("{name} follows the song's tempo, played at {bpm} BPM.", { name: clip.name, bpm: formatBpm(reply.bpm) }));
    onClose();
  };

  return (
    <Dialog
      title={t("Clip Tempo")}
      actions={[
        { label: t("Cancel"), onClick: onClose },
        { label: t("Follow at This Tempo"), kind: "primary", onClick: () => void apply() },
      ]}
      onCancel={onClose}
    >
      <label className="clip-tempo-field">
        <span>{t("The tempo {name} was played at (BPM)", { name: clip.name })}</span>
        <input
          autoFocus
          inputMode="decimal"
          value={text}
          onChange={(e) => {
            setText(e.target.value);
            setExact(null);
            setError(null);
          }}
          onKeyDown={(e) => {
            e.stopPropagation();
            if (e.key === "Enter") void apply();
          }}
        />
      </label>
      <TempoSteps value={fieldBpm} min={30} max={400} onStep={choose} />
      <p className="clip-tempo-detected" aria-live="polite">
        {detected === undefined ? (
          t("Listening for its tempo…")
        ) : detected === null ? (
          detectError ? t("Couldn't listen for its tempo: {error}", { error: detectError }) : t("No steady beat found in its file.")
        ) : (
          <>
            {t("It sounds like {bpm} BPM.", { bpm: formatDetected(detected) })}{" "}
            <button
              type="button"
              className="clip-tempo-use"
              onClick={() => choose(detected)}
            >
              {t("Use {bpm}", { bpm: formatDetected(detected) })}
            </button>
          </>
        )}
      </p>
      <p className="clip-tempo-note" role="status">
        {error ??
          (clip.fileBpm !== null
            ? t("Its file says {bpm} BPM.", { bpm: formatBpm(clip.fileBpm) })
            : t("The clip then follows the song's tempo: it plays faster or slower so its beats land on the song's."))}
      </p>
    </Dialog>
  );
}

/** Pitch (semitones and cents) and speed (%), and the stretcher's quality. One undo step. */
function PitchSpeedDialog({ clip, onClose, onNotice }: { clip: AudioClipState; onClose: () => void; onNotice?: (message: string) => void }) {
  const totalCents = Math.round(clip.pitch * 100);
  const [semitones, setSemitones] = useState(String(Math.trunc(totalCents / 100)));
  const [cents, setCents] = useState(String(totalCents % 100));
  // Shown to 0.1%: a dragged stretch has an exact speed, which is only sent again if this is edited.
  const shownSpeed = String(Math.round(clip.speed * 1000) / 10);
  const [speed, setSpeed] = useState(shownSpeed);
  const [quality, setQuality] = useState<StretchQuality>(clip.stretchQuality);
  const [error, setError] = useState<string | null>(null);

  const number = (text: string) => parseFloat(text.replace(",", ".").trim());

  const apply = async (reset = false) => {
    const st = reset ? 0 : number(semitones || "0");
    const c = reset ? 0 : number(cents || "0");
    const pct = reset ? 100 : number(speed);
    if (!Number.isFinite(st) || !Number.isFinite(c)) return setError(t("Type the pitch as semitones and cents, like 3 and 50."));
    if (!Number.isInteger(st)) return setError(t("Semitones are whole numbers; put the rest in cents."));
    if (Math.abs(c) > 99) return setError(t("Cents are between -99 and 99."));
    if (!clip.followTempo && !Number.isFinite(pct)) return setError(t("Type a speed in %, like 100."));
    const pitch = st + c / 100;
    const changes: { pitch?: number; speed?: number; quality?: StretchQuality } = {};
    if (Math.round(pitch * 100) !== totalCents) changes.pitch = pitch;
    if (!clip.followTempo && (reset ? Math.abs(clip.speed - 1) > 1e-9 : speed.trim() !== shownSpeed)) changes.speed = pct / 100;
    if (quality !== clip.stretchQuality) changes.quality = quality;
    if (Object.keys(changes).length === 0) return onClose();
    const reply = await send({ type: "clip.setStretch", id: clip.id, ...changes });
    if (!reply.ok) return setError(reply.error);
    onNotice?.(
      `${clip.name}: ${reply.pitch === 0 ? t("original pitch") : t("pitch {pitch}", { pitch: formatPitch(reply.pitch) })}${clip.followTempo ? "" : t(", speed {speed}", { speed: formatSpeed(reply.speed) })}`,
    );
    onClose();
  };

  const field = (label: string, value: string, set: (v: string) => void, unit: string, disabled = false) => (
    <label className="clip-tempo-field clip-stretch-field">
      <span>{label}</span>
      <span className="clip-stretch-input">
        <input
          inputMode="decimal"
          value={value}
          disabled={disabled}
          onChange={(e) => {
            set(e.target.value);
            setError(null);
          }}
          onKeyDown={(e) => {
            e.stopPropagation();
            if (e.key === "Enter") void apply();
          }}
        />
        <span aria-hidden="true">{unit}</span>
      </span>
    </label>
  );

  return (
    <Dialog
      title={t("Pitch and Speed")}
      actions={[
        { label: t("Reset"), onClick: () => void apply(true) },
        { label: t("Cancel"), onClick: onClose },
        { label: t("Apply"), kind: "primary", onClick: () => void apply() },
      ]}
      onCancel={onClose}
    >
      <div className="clip-stretch-grid">
        {field(t("Pitch"), semitones, setSemitones, t("semitones"))}
        {field(t("Fine"), cents, setCents, t("cents"))}
        {field(t("Speed"), clip.followTempo ? "" : speed, setSpeed, "%", clip.followTempo)}
        <label className="clip-tempo-field clip-stretch-field">
          <span>{t("Quality")}</span>
          <select value={quality} onChange={(e) => setQuality(e.target.value as StretchQuality)}>
            <option value="best">{t("Best")}</option>
            <option value="faster">{t("Faster (less CPU)")}</option>
          </select>
        </label>
      </div>
      <p className="clip-tempo-note" role="status">
        {error ??
          (clip.followTempo
            ? t("{name} follows the song's tempo, so its speed comes from the tempo (Clip Tempo… to change). Pitch changes keep its length.", { name: clip.name })
            : t("Speed changes keep the pitch, and pitch changes keep the length. Ctrl+drag a clip's edge to stretch it."))}
      </p>
    </Dialog>
  );
}
