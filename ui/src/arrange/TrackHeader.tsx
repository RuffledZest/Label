import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { TrackState } from "../bridge/protocol";

const MIN_DB = -60;
const MAX_DB = 6;

const formatDb = (db: number) => (db <= MIN_DB ? "−∞" : `${db > 0 ? "+" : db < 0 ? "−" : ""}${Math.abs(db).toFixed(1)}`);

export function TrackHeader({ track, onNotice }: { track: TrackState; onNotice: (message: string) => void }) {
  const [renaming, setRenaming] = useState(false);
  // While the fader is held, show the local value; send once on release (one undo step).
  const [volume, setVolume] = useState<number | null>(null);
  const shownVolume = volume ?? Math.max(MIN_DB, track.volumeDb);

  return (
    <div className="track-header" data-kind={track.kind} style={{ "--track-colour": track.colour } as React.CSSProperties}>
      <span className="track-colour" aria-hidden="true" />

      <div className="track-title">
        {renaming ? (
          <RenameField
            initial={track.name}
            onDone={(name) => {
              setRenaming(false);
              if (name !== null && name.trim() && name !== track.name) send({ type: "track.rename", id: track.id, name });
            }}
          />
        ) : (
          <button type="button" className="track-name" title="Double-click to rename" onDoubleClick={() => setRenaming(true)}>
            {track.name}
          </button>
        )}

        <button
          type="button"
          className="track-delete"
          aria-label={`Delete track ${track.name}`}
          title="Delete track (undo with Ctrl+Z)"
          onClick={() => send({ type: "track.delete", id: track.id })}
        >
          <svg viewBox="0 0 12 12" aria-hidden="true">
            <path d="M3 3l6 6M9 3l-6 6" />
          </svg>
        </button>
      </div>

      <div className="track-controls">
        <button
          type="button"
          className="toggle toggle-mute"
          aria-pressed={track.mute}
          aria-label={`Mute ${track.name}`}
          title="Mute"
          onClick={() => send({ type: "track.setMute", id: track.id, on: !track.mute })}
        >
          M
        </button>
        <button
          type="button"
          className="toggle toggle-solo"
          aria-pressed={track.solo}
          aria-label={`Solo ${track.name}`}
          title="Solo"
          onClick={() => send({ type: "track.setSolo", id: track.id, on: !track.solo })}
        >
          S
        </button>

        <label className="track-volume">
          <span className="sr-only">Volume for {track.name}</span>
          <input
            type="range"
            min={MIN_DB}
            max={MAX_DB}
            step={0.1}
            value={shownVolume}
            onChange={(e) => setVolume(Number(e.target.value))}
            onPointerUp={() => commitVolume()}
            onKeyUp={() => commitVolume()}
            onDoubleClick={() => send({ type: "track.setVolume", id: track.id, db: 0 })}
            title="Double-click for 0 dB"
          />
          <output className="track-volume-value">{formatDb(shownVolume)}</output>
        </label>
      </div>

      {track.kind === "vocal" && track.vocal && <VoiceRow track={track} onNotice={onNotice} />}
    </div>
  );

  function commitVolume() {
    if (volume === null) return;
    const db = volume <= MIN_DB ? -100 : volume;
    setVolume(null);
    if (Math.abs(db - track.volumeDb) > 0.01) send({ type: "track.setVolume", id: track.id, db });
  }
}

/** A vocal track's voicebank, and how its rendering is going. */
function VoiceRow({ track, onNotice }: { track: TrackState; onNotice: (message: string) => void }) {
  const vocal = track.vocal!;
  const choose = () =>
    send({ type: "vocal.setVoice", trackId: track.id }).then((r) => {
      if (!r.ok) onNotice(r.error);
    });

  if (!vocal.voice) {
    return (
      <div className="track-voice">
        <button type="button" className="track-voice-choose" onClick={choose} title="Choose the folder of a UTAU voicebank (the one with oto.ini)">
          Choose voice…
        </button>
      </div>
    );
  }

  const rendering = vocal.rendered < vocal.phrases;
  const missing = vocal.missing.length;

  return (
    <div className="track-voice">
      <button
        type="button"
        className="track-voice-name"
        data-error={vocal.voice.error !== null}
        onClick={choose}
        title={vocal.voice.error ?? `${vocal.voice.path}\nClick to choose another voice`}
      >
        {vocal.voice.error ? `${vocal.voice.name} (not found)` : vocal.voice.name}
      </button>
      {!vocal.voice.error && rendering && (
        <span className="track-voice-status" role="status" data-busy="true">
          Rendering {vocal.rendered}/{vocal.phrases}
        </span>
      )}
      {!vocal.voice.error && !rendering && missing > 0 && (
        <span className="track-voice-status" data-warning="true" title={`No sound in this voicebank for: ${vocal.missing.join(", ")}. Sung on its vowel instead.`}>
          {missing} lyric{missing > 1 ? "s" : ""} missing
        </span>
      )}
    </div>
  );
}

function RenameField({ initial, onDone }: { initial: string; onDone: (name: string | null) => void }) {
  const ref = useRef<HTMLInputElement>(null);
  const done = useRef(false);

  useEffect(() => {
    ref.current?.focus();
    ref.current?.select();
  }, []);

  const finish = (name: string | null) => {
    if (done.current) return;
    done.current = true;
    onDone(name);
  };

  return (
    <input
      ref={ref}
      className="track-rename"
      defaultValue={initial}
      aria-label="Track name"
      maxLength={100}
      onKeyDown={(e) => {
        if (e.key === "Enter") finish(e.currentTarget.value);
        if (e.key === "Escape") finish(null);
        e.stopPropagation(); // typing here must not trigger shortcuts
      }}
      onBlur={(e) => finish(e.currentTarget.value)}
    />
  );
}
