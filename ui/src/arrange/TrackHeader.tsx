import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { SaveTemplateDialog } from "../templates/TemplatesDialog";
import { send } from "../bridge/client";
import type { DiffSingerVoice, InputState, TrackState, VocalState } from "../bridge/protocol";
import { faderToDb } from "../automation/curve";
import { automatedLane, useAutomatedValue } from "../automation/useAutomatedValue";
import { AutomationToggle } from "../automation/AutomationLane";
import { Menu, type MenuItem } from "../components/Menu";
import { TRACK_COLOURS, neighbourMove, type Move } from "./trackOrder";

const MIN_DB = -60;
const MAX_DB = 6;

const formatDb = (db: number) => (db <= MIN_DB ? "−∞" : `${db > 0 ? "+" : db < 0 ? "−" : ""}${Math.abs(db).toFixed(1)}`);

export function TrackHeader({
  track,
  inputs,
  onNotice,
  current = false,
  onChoose,
  all = [],
  onReorderStart,
}: {
  track: TrackState;
  inputs: InputState[];
  onNotice: (message: string) => void;
  /** The track the user is on (state/currentTrack.ts): highlighted; an instrument plays MIDI. */
  current?: boolean;
  onChoose?: (id: string) => void;
  /** Every track, folders and collapsed folders' tracks included, top to bottom (for Alt+Up/Down,
      the Move items and the folder items). */
  all?: TrackState[];
  /** A press on the header that may become a drag to reorder (Arrange draws where it lands). */
  onReorderStart?: (e: React.PointerEvent<HTMLDivElement>, id: string) => void;
}) {
  const [renaming, setRenaming] = useState(false);
  const [savingTemplate, setSavingTemplate] = useState(false);
  // While the fader is held, show the local value; send once on release (one undo step).
  const [volume, setVolume] = useState<number | null>(null);
  // An automated volume shows where its curve is (at the playhead, or live while playing).
  const automated = useAutomatedValue(automatedLane(track, track.automation.volume));
  const shownVolume = volume ?? Math.max(MIN_DB, automated !== undefined ? faderToDb(automated) : track.volumeDb);
  // After Alt+Up/Down (or the menu's Move), the name keeps the keyboard: the browser drops focus
  // from an element whose node moves, which a track moving down does.
  const nameRef = useRef<HTMLButtonElement>(null);
  const refocus = useRef(false);
  useLayoutEffect(() => {
    if (!refocus.current) return;
    refocus.current = false;
    nameRef.current?.focus();
  }, [all]);
  const isFolder = track.kind === "folder";
  const folder = track.parent ? all.find((t) => t.id === track.parent) : undefined;
  const inFolder = isFolder ? all.filter((t) => t.parent === track.id).length : 0;

  return (
    <div
      className="track-header"
      data-kind={track.kind}
      data-in-folder={!!track.parent}
      data-current={current}
      onPointerDown={(e) => {
        onChoose?.(track.id);
        // Presses in the colour menu (a portal, but React passes its events up here) aren't drags.
        if (!e.currentTarget.contains(e.target as Node)) return;
        // The header's own controls (and the name being typed) keep their presses.
        const target = e.target as HTMLElement;
        if (e.button === 0 && !renaming && !target.closest("input, select, .track-controls, .track-delete, .track-colour, .track-input, .track-voice, button:not(.track-name)"))
          onReorderStart?.(e, track.id);
      }}
      onKeyDown={(e) => {
        // Alt+Up/Down on the header (its name has the keyboard) moves the track one place.
        if (!e.altKey || (e.key !== "ArrowUp" && e.key !== "ArrowDown") || renaming) return;
        // Not from the header's other controls (Alt+Down opens a list; the slider has its own keys).
        const from = e.target as HTMLElement;
        if (from !== e.currentTarget && !from.closest(".track-name")) return;
        e.preventDefault();
        e.stopPropagation();
        move(e.key === "ArrowUp" ? -1 : 1);
      }}
      data-recording-row={track.kind === "audio" && (track.armed || !!track.input)}
      data-frozen={!!track.frozen}
      style={{ "--track-colour": track.colour } as React.CSSProperties}
    >
      <div className="track-colour-slot">
        <Menu
          label={`Colour and order of ${track.name}`}
          buttonClassName="track-colour"
          buttonContent={<span className="sr-only">Colour and order of {track.name}</span>}
          items={menuItems()}
        />
        {savingTemplate && (
          <SaveTemplateDialog
            suggestedName={track.name}
            trackId={track.id}
            onClose={() => setSavingTemplate(false)}
            onDone={(message) => {
              setSavingTemplate(false);
              onNotice(message);
            }}
          />
        )}
      </div>

      <div className="track-title">
        {isFolder && (
          <button
            type="button"
            className="folder-toggle"
            aria-expanded={!track.collapsed}
            aria-label={`${track.collapsed ? "Show" : "Hide"} the tracks in ${track.name}`}
            title={track.collapsed ? "Show its tracks" : "Hide its tracks (they still play)"}
            onClick={() => send({ type: "folder.setCollapsed", id: track.id, on: !track.collapsed })}
          >
            <svg viewBox="0 0 12 12" aria-hidden="true">
              <path d="M4 2.5L8 6l-4 3.5" />
            </svg>
          </button>
        )}
        {renaming ? (
          <RenameField
            initial={track.name}
            onDone={(name) => {
              setRenaming(false);
              if (name !== null && name.trim() && name !== track.name) send({ type: "track.rename", id: track.id, name });
            }}
          />
        ) : (
          <button ref={nameRef} type="button" className="track-name" title="Double-click to rename" onDoubleClick={() => setRenaming(true)}>
            {track.name}
          </button>
        )}
        {(track.frozen || track.freezing) && (
          <button
            type="button"
            className="track-frozen"
            data-busy={!!track.freezing}
            disabled={!!track.freezing}
            aria-label={track.freezing ? `Freezing ${track.name}` : `${track.name} is frozen. Unfreeze`}
            title={
              track.freezing
                ? "Freezing: its sound is being rendered"
                : "Frozen: it plays a rendered file of its sound, and its clips and effects are locked. Click to unfreeze."
            }
            onClick={() => unfreeze()}
          >
            <svg viewBox="0 0 12 12" aria-hidden="true">
              <path d="M6 1v10M1.7 3.5l8.6 5M1.7 8.5l8.6-5M4.5 1.8L6 3l1.5-1.2M4.5 10.2L6 9l1.5 1.2" />
            </svg>
          </button>
        )}
        {isFolder && (
          <span
            className="folder-count"
            title={
              track.vca
                ? `A VCA: its fader moves the faders of its ${inFolder} track${inFolder === 1 ? "" : "s"}`
                : `${inFolder} track${inFolder === 1 ? "" : "s"} play through this folder's fader`
            }
          >
            {inFolder}
          </span>
        )}

        <button
          type="button"
          className="track-delete"
          aria-label={isFolder ? `Delete folder ${track.name} and its tracks` : `Delete track ${track.name}`}
          title={isFolder ? "Delete the folder and its tracks (undo with Ctrl+Z; the colour bar's menu can unpack it instead)" : "Delete track (undo with Ctrl+Z)"}
          onClick={() => send({ type: "track.delete", id: track.id })}
        >
          <svg viewBox="0 0 12 12" aria-hidden="true">
            <path d="M3 3l6 6M9 3l-6 6" />
          </svg>
        </button>
      </div>

      <div className="track-controls">
        {(track.kind === "audio" || track.kind === "instrument" || track.kind === "vocal") && (
          <button
            type="button"
            className="toggle toggle-arm"
            aria-pressed={!!track.armed}
            aria-label={`Arm ${track.name} for recording`}
            data-live={track.kind !== "audio" && !track.armed && !!track.live}
            disabled={!!track.frozen}
            title={
              track.frozen
                ? "Frozen: it can't record or play MIDI until it's unfrozen"
                : track.kind === "vocal"
                ? track.armed
                  ? "Armed: your MIDI keyboard (or musical typing, Ctrl+K) plays a tone for the notes, and R records them for the voice to sing"
                  : track.live
                    ? "Selected, so your MIDI keyboard and musical typing (Ctrl+K) play a tone for the notes, and R records them to sing. Click to keep it armed."
                    : "Arm to play notes from a MIDI keyboard or musical typing (Ctrl+K), and to record them to sing"
                : track.kind === "instrument"
                ? track.armed
                  ? "Armed: plays your MIDI keyboard (or musical typing, Ctrl+K) and records it when you press Record (R)"
                  : track.live
                    ? "Selected, so it plays your MIDI keyboard and musical typing (Ctrl+K) and records with R. Click to keep it armed when you select another track."
                    : "Arm to play it from a MIDI keyboard or musical typing (Ctrl+K), and to record"
                : track.armed
                  ? "Armed: records when you press Record (R)"
                  : "Arm for recording"
            }
            onClick={() =>
              send({ type: "track.setArm", id: track.id, on: !track.armed }).then((r) => {
                if (!r.ok) onNotice(r.error);
              })
            }
          >
            <svg viewBox="0 0 12 12" aria-hidden="true">
              <circle cx="6" cy="6" r="3.5" />
            </svg>
          </button>
        )}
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
        <AutomationToggle track={track} onNotice={onNotice} />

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
      {track.kind === "audio" && (track.armed || !!track.input) && <InputRow track={track} inputs={inputs} onNotice={onNotice} />}
    </div>
  );

  function move(direction: -1 | 1) {
    const to = neighbourMove(all, track.id, direction);
    if (to) moveTo(to);
  }

  function moveTo(to: Move) {
    refocus.current = true;
    send({ type: "track.move", id: track.id, before: to.before, ...(to.into ? { into: to.into } : {}) }).then((r) => {
      if (r.ok) return;
      refocus.current = false;
      onNotice(r.error);
    });
  }

  /** Folder items: unpack a folder; put a track in a new folder, into another one, or out. */
  function folderItems(): MenuItem[] {
    if (isFolder)
      return [
        {
          label: "Unpack Folder",
          disabled: inFolder === 0,
          onSelect: () => send({ type: "folder.unpack", id: track.id }).then((r) => !r.ok && onNotice(r.error)),
        },
        {
          label: "VCA Fader",
          checked: !!track.vca,
          onSelect: () => send({ type: "folder.setVca", id: track.id, on: !track.vca }).then((r) => !r.ok && onNotice(r.error)),
        },
      ];
    if (track.kind === "bus") return [];
    const others = all.filter((t) => t.kind === "folder" && t.id !== track.parent);
    return [
      {
        label: "New Folder With This Track",
        onSelect: () => send({ type: "track.add", kind: "folder", tracks: [track.id] }).then((r) => !r.ok && onNotice(r.error)),
      },
      ...others.map((f) => ({ label: `Move Into ${f.name}`, onSelect: () => moveTo({ before: "", into: f.id }) })),
      ...(folder ? [{ label: `Take Out of ${folder.name}`, onSelect: () => moveTo({ before: nextTopLevelAfter(folder.id) }) }] : []),
    ];
  }

  /** The top-level item after a folder ("" at the end): where a track taken out of it goes. */
  function nextTopLevelAfter(folderId: string) {
    const tops = all.filter((t) => !t.parent);
    const i = tops.findIndex((t) => t.id === folderId);
    return tops[i + 1]?.id ?? "";
  }

  function menuItems(): MenuItem[] {
    const colour = track.colour.toLowerCase();
    return [
      ...TRACK_COLOURS.map((c) => ({
        label: c.name,
        swatch: c.colour,
        checked: c.colour === colour,
        onSelect: () => {
          if (c.colour !== colour) send({ type: "track.setColour", id: track.id, colour: c.colour });
        },
      })),
      { separator: true as const },
      { label: "Move Up", shortcut: "Alt+↑", disabled: neighbourMove(all, track.id, -1) === null, onSelect: () => move(-1) },
      { label: "Move Down", shortcut: "Alt+↓", disabled: neighbourMove(all, track.id, 1) === null, onSelect: () => move(1) },
      ...(() => {
        const items = folderItems();
        return items.length ? [{ separator: true as const }, ...items] : [];
      })(),
      // A track's setup as a template (+ Track adds it): not folders or buses.
      ...(isFolder || track.kind === "bus"
        ? []
        : [
            { separator: true as const },
            { label: "Save as Track Template…", onSelect: () => setSavingTemplate(true) },
            // Its sound on a new audio track below it (mixing step 8); this one is muted and kept.
            {
              label: "Bounce in Place",
              disabled: track.clips.length === 0,
              onSelect: () => {
                onNotice(`Bouncing ${track.name}…`);
                send({ type: "track.bounce", id: track.id }).then((r) => onNotice(r.ok ? `${track.name} bounced to a new track (the original is muted).` : r.error));
              },
            },
            // Plays a rendered file of its sound in place of its instrument and effects (mixing step 8).
            track.frozen
              ? { label: "Unfreeze Track", onSelect: () => unfreeze() }
              : {
                  label: "Freeze Track",
                  disabled: track.clips.length === 0 || !!track.freezing,
                  onSelect: () => {
                    onNotice(`Freezing ${track.name}…`);
                    send({ type: "track.freeze", id: track.id }).then((r) =>
                      onNotice(r.ok ? `${track.name} is frozen: it plays its rendered sound, and its clips and effects are locked.` : r.error),
                    );
                  },
                },
          ]),
    ];
  }

  function unfreeze() {
    send({ type: "track.unfreeze", id: track.id }).then((r) => onNotice(r.ok ? `${track.name} plays live again.` : r.error));
  }

  function commitVolume() {
    if (volume === null) return;
    const db = volume <= MIN_DB ? -100 : volume;
    setVolume(null);
    if (Math.abs(db - track.volumeDb) > 0.01) send({ type: "track.setVolume", id: track.id, db });
  }
}

/** An audio track's input and whether it is heard while armed. */
function InputRow({ track, inputs, onNotice }: { track: TrackState; inputs: InputState[]; onNotice: (message: string) => void }) {
  const report = (r: { ok: boolean; error?: string }) => {
    if (!r.ok && r.error) onNotice(r.error);
  };

  return (
    <div className="track-input">
      <label className="track-input-choice">
        <span className="sr-only">Input for {track.name}</span>
        <select value={track.input ?? ""} onChange={(e) => send({ type: "track.setInput", id: track.id, input: e.target.value }).then(report)}>
          <option value="">No input</option>
          {inputs.map((input) => (
            <option key={input.id} value={input.id}>
              {input.name}
              {input.channels === 2 ? " (stereo)" : ""}
            </option>
          ))}
        </select>
      </label>
      <button
        type="button"
        className="toggle toggle-monitor"
        aria-pressed={!!track.monitor}
        aria-label={`Hear the input of ${track.name} while armed`}
        title={track.monitor ? "Monitoring: you hear the input while armed" : "Not monitoring (use this if you listen through your interface)"}
        onClick={() => send({ type: "track.setMonitor", id: track.id, on: !track.monitor }).then(report)}
      >
        <svg viewBox="0 0 12 12" aria-hidden="true">
          <path d="M2 8V6.5a4 4 0 018 0V8M2 8h1.5v2.5H2zM8.5 8H10v2.5H8.5z" />
        </svg>
      </button>
    </div>
  );
}

/** A vocal track's voicebank, and how its rendering is going. Also the Label Vocal plugin's voice
    (ui/src/plugin), which has a vocal part but no track. */
export function VoiceRow({ track, onNotice }: { track: Pick<TrackState, "id" | "vocal">; onNotice: (message: string) => void }) {
  const vocal = track.vocal!;
  const choose = () =>
    send({ type: "vocal.setVoice", trackId: track.id }).then((r) => {
      if (!r.ok) onNotice(r.error);
    });

  if (!vocal.voice) {
    return (
      <div className="track-voice">
        <button
          type="button"
          className="track-voice-choose"
          onClick={choose}
          title="Choose a voice folder: a UTAU voicebank (with oto.ini) or a DiffSinger voice (with dsconfig.yaml)"
        >
          Choose voice…
        </button>
      </div>
    );
  }

  if (vocal.voice.kind === "diffsinger") return <DiffSingerVoiceRow vocal={vocal} voice={vocal.voice} choose={choose} onNotice={onNotice} />;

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

/** A DiffSinger voice: its name, and what it still needs (a vocoder), how its rendering is going,
    or why a phrase couldn't be sung. One status at a time: the header is narrow. */
function DiffSingerVoiceRow({
  vocal,
  voice,
  choose,
  onNotice,
}: {
  vocal: VocalState;
  voice: DiffSingerVoice;
  choose: () => void;
  onNotice: (message: string) => void;
}) {
  const chooseVocoders = () =>
    send({ type: "vocal.setVocodersFolder" }).then((r) => {
      if (!r.ok) onNotice(r.error);
    });

  const vocoderError = voice.vocoder?.error ?? null;
  const ready = !voice.error && vocoderError === null;
  const rendering = ready && vocal.rendered < vocal.phrases;
  const problem = ready && !rendering ? voice.notice : null;
  const missing = ready && !rendering && !problem ? vocal.missing.length : 0;

  return (
    <div className="track-voice">
      <button
        type="button"
        className="track-voice-name"
        data-error={voice.error !== null}
        onClick={choose}
        title={voice.error ?? `${voice.path}\nClick to choose another voice`}
      >
        {voice.error ? `${voice.name} (can't load)` : voice.name}
      </button>
      {/* The kind, when nothing else needs the room (only DiffSinger voices need a vocoder anyway). */}
      {ready && !rendering && !problem && missing === 0 && <span className="track-voice-kind">DiffSinger</span>}
      {!voice.error && vocoderError !== null && (
        <button
          type="button"
          className="track-voice-choose"
          data-warning="true"
          onClick={chooseVocoders}
          title={`${vocoderError}\nClick to choose the folder your DiffSinger vocoders are in.`}
        >
          Needs vocoder…
        </button>
      )}
      {rendering && (
        <span className="track-voice-status" role="status" data-busy="true">
          Rendering {vocal.rendered}/{vocal.phrases}
        </span>
      )}
      {problem && (
        <span className="track-voice-status" data-warning="true" title={`${problem}\nLabel tries that phrase again shortly.`}>
          Couldn't sing
        </span>
      )}
      {missing > 0 && (
        <span className="track-voice-status" data-warning="true" title={`This voice's dictionary has no pronunciation for: ${vocal.missing.join(", ")}. Sung as silence.`}>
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
