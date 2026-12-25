import { Range } from "../components/Range";
import { KindIcon } from "../components/KindIcon";
import { ChannelMeter } from "../mixer/ChannelMeter";
import { useLayoutEffect, useRef, useState } from "react";
import { SaveTemplateDialog } from "../templates/TemplatesDialog";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { DiffSingerVoice, InputState, TrackState, VocalState } from "../bridge/protocol";
import { faderToDb } from "../automation/curve";
import { automatedLane, useAutomatedValue } from "../automation/useAutomatedValue";
import { AutomationToggle } from "../automation/AutomationLane";
import { openContextMenu } from "../components/ContextMenu";
import { Menu, type MenuItem } from "../components/Menu";
import { RenameField } from "./RenameField";
import { useMidiControl } from "../mixer/midiControl";
import { TrackVoiceButton } from "../vocal/TrackVoiceButton";
import { MissingLyrics, type FindNotes } from "../vocal/MissingLyrics";
import { VoicePicture } from "../vocal/VoicePicture";
import { TRACK_COLOURS, neighbourMove, type Move } from "./trackOrder";

const MIN_DB = -60;
const MAX_DB = 6;

const formatDb = (db: number) => (db <= MIN_DB ? "−∞" : `${db > 0 ? "+" : db < 0 ? "−" : ""}${Math.abs(db).toFixed(1)}`);

export function TrackHeader({
  track,
  inputs,
  onNotice,
  onChangeSound,
  onOpenClip,
  current = false,
  onChoose,
  all = [],
  onReorderStart,
}: {
  track: TrackState;
  inputs: InputState[];
  onNotice: (message: string) => void;
  /** Shows the instruments to choose from. */
  onChangeSound?: () => void;
  /** Opens a clip in its editor. */
  onOpenClip?: (clipId: string) => void;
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
  const midi = useMidiControl(track.automation.volume, t("Volume for {name}", { name: track.name }));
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
      onContextMenu={(e) => {
        // Not from the header's portals (a menu's list, the template dialog).
        if (!e.currentTarget.contains(e.target as Node)) return;
        openContextMenu(e, t("Track {name}", { name: track.name }), [
          { label: t("Rename"), onSelect: () => setRenaming(true) },
          ...trackItems(),
          { separator: true },
          ...colourItems(),
          { separator: true },
          {
            label: isFolder ? t("Delete Folder and Its Tracks") : t("Delete Track"),
            onSelect: () => void send({ type: "track.delete", id: track.id }).then((r) => !r.ok && onNotice(r.error)),
          },
        ]);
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
          label={t("Colour and order of {name}", { name: track.name })}
          buttonClassName="track-colour"
          buttonContent={<span className="sr-only">{t("Colour and order of {name}", { name: track.name })}</span>}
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
            aria-label={t(track.collapsed ? "Show the tracks in {name}" : "Hide the tracks in {name}", { name: track.name })}
            title={track.collapsed ? t("Show its tracks") : t("Hide its tracks (they still play)")}
            onClick={() => send({ type: "folder.setCollapsed", id: track.id, on: !track.collapsed })}
          >
            <svg viewBox="0 0 12 12" aria-hidden="true">
              <path d="M4 2.5L8 6l-4 3.5" />
            </svg>
          </button>
        )}
        {!isFolder && <KindIcon track={track} />}
        {renaming ? (
          <RenameField
            initial={track.name}
            label={t("Track name")}
            onDone={(name) => {
              setRenaming(false);
              if (name !== null && name.trim() && name !== track.name) send({ type: "track.rename", id: track.id, name });
            }}
          />
        ) : (
          <button ref={nameRef} type="button" className="track-name" title={t("Double-click to rename")} onDoubleClick={() => setRenaming(true)}>
            {track.name}
          </button>
        )}
        {(track.frozen || track.freezing) && (
          <button
            type="button"
            className="track-frozen"
            data-busy={!!track.freezing}
            disabled={!!track.freezing}
            aria-label={t(track.freezing ? "Freezing {name}" : "{name} is frozen. Unfreeze", { name: track.name })}
            title={
              track.freezing
                ? t("Freezing: its sound is being rendered")
                : t("Frozen: it plays a rendered file of its sound, and its clips and effects are locked. Click to unfreeze.")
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
                ? t(inFolder === 1 ? "A VCA: its fader moves the fader of its one track" : "A VCA: its fader moves the faders of its {count} tracks", { count: inFolder })
                : t(inFolder === 1 ? "One track plays through this folder's fader" : "{count} tracks play through this folder's fader", { count: inFolder })
            }
          >
            {inFolder}
          </span>
        )}

        <button
          type="button"
          className="track-delete"
          aria-label={t(isFolder ? "Delete folder {name} and its tracks" : "Delete track {name}", { name: track.name })}
          title={isFolder ? t("Delete the folder and its tracks (undo with Ctrl+Z; the colour bar's menu can unpack it instead)") : t("Delete track (undo with Ctrl+Z)")}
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
            aria-label={t("Arm {name} for recording", { name: track.name })}
            data-live={track.kind !== "audio" && !track.armed && !!track.live}
            disabled={!!track.frozen}
            title={
              track.frozen
                ? t("Frozen: it can't record or play MIDI until it's unfrozen")
                : track.kind === "vocal"
                ? track.armed
                  ? t("Armed: your MIDI keyboard (or musical typing, Ctrl+K) plays a tone for the notes, and R records them for the voice to sing")
                  : track.live
                    ? t("Selected, so your MIDI keyboard and musical typing (Ctrl+K) play a tone for the notes, and R records them to sing. Click to keep it armed.")
                    : t("Arm to play notes from a MIDI keyboard or musical typing (Ctrl+K), and to record them to sing")
                : track.kind === "instrument"
                ? track.armed
                  ? t("Armed: plays your MIDI keyboard (or musical typing, Ctrl+K) and records it when you press Record (R)")
                  : track.live
                    ? t("Selected, so it plays your MIDI keyboard and musical typing (Ctrl+K) and records with R. Click to keep it armed when you select another track.")
                    : t("Arm to play it from a MIDI keyboard or musical typing (Ctrl+K), and to record")
                : track.armed
                  ? t("Armed: records when you press Record (R)")
                  : t("Arm for recording")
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
          aria-label={t("Mute {name}", { name: track.name })}
          title={t("Mute")}
          onClick={() => send({ type: "track.setMute", id: track.id, on: !track.mute })}
        >
          M
        </button>
        <button
          type="button"
          className="toggle toggle-solo"
          aria-pressed={track.solo}
          aria-label={t("Solo {name}", { name: track.name })}
          title={t("Solo")}
          onClick={() => send({ type: "track.setSolo", id: track.id, on: !track.solo })}
        >
          S
        </button>
        <AutomationToggle track={track} onNotice={onNotice} />

        <label className="track-volume">
          <span className="sr-only">{t("Volume for {name}", { name: track.name })}</span>
          <Range
            {...midi}
            min={MIN_DB}
            max={MAX_DB}
            step={0.1}
            value={shownVolume}
            onChange={(e) => setVolume(Number(e.target.value))}
            onPointerUp={() => commitVolume()}
            onKeyUp={() => commitVolume()}
            onDoubleClick={() => send({ type: "track.setVolume", id: track.id, db: 0 })}
            title={t("Double-click for 0 dB")}
          />
          <output className="track-volume-value">{formatDb(shownVolume)}</output>
        </label>
      </div>

      {/* Its level after the fader, as in the mixer. A VCA has none: no sound goes through it. */}
      {!track.vca && <ChannelMeter read={(live) => live.levels[track.id]} />}

      {track.kind === "vocal" && track.vocal && (
        <VoiceRow track={track} onNotice={onNotice} find={onOpenClip && { clips: track.clips.flatMap((c) => (c.kind === "midi" ? [c] : [])), onOpenClip }} />
      )}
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
          label: t("Unpack Folder"),
          disabled: inFolder === 0,
          onSelect: () => send({ type: "folder.unpack", id: track.id }).then((r) => !r.ok && onNotice(r.error)),
        },
        {
          label: t("VCA Fader"),
          checked: !!track.vca,
          onSelect: () => send({ type: "folder.setVca", id: track.id, on: !track.vca }).then((r) => !r.ok && onNotice(r.error)),
        },
      ];
    if (track.kind === "bus") return [];
    const others = all.filter((t) => t.kind === "folder" && t.id !== track.parent);
    return [
      {
        label: t("New Folder With This Track"),
        onSelect: () => send({ type: "track.add", kind: "folder", tracks: [track.id] }).then((r) => !r.ok && onNotice(r.error)),
      },
      ...others.map((f) => ({ label: t("Move Into {name}", { name: f.name }), onSelect: () => moveTo({ before: "", into: f.id }) })),
      ...(folder ? [{ label: t("Take Out of {name}", { name: folder.name }), onSelect: () => moveTo({ before: nextTopLevelAfter(folder.id) }) }] : []),
    ];
  }

  /** The top-level item after a folder ("" at the end): where a track taken out of it goes. */
  function nextTopLevelAfter(folderId: string) {
    const tops = all.filter((t) => !t.parent);
    const i = tops.findIndex((t) => t.id === folderId);
    return tops[i + 1]?.id ?? "";
  }

  /** The colour bar's menu. */
  function menuItems(): MenuItem[] {
    return [...colourItems(), { separator: true }, ...trackItems()];
  }

  function colourItems(): MenuItem[] {
    const colour = track.colour.toLowerCase();
    return TRACK_COLOURS.map((c) => ({
      label: t(c.name),
      swatch: c.colour,
      checked: c.colour === colour,
      onSelect: () => {
        if (c.colour !== colour) send({ type: "track.setColour", id: track.id, colour: c.colour });
      },
    }));
  }

  function trackItems(): MenuItem[] {
    return [
      ...(track.kind === "instrument"
        ? [
            {
              label: t("Change Sound…"),
              onSelect: () => {
                onChoose?.(track.id);
                onChangeSound?.();
              },
            },
          ]
        : []),
      // A folder has no copy of its own yet, and each bus has its own number in the song.
      ...(isFolder || track.kind === "bus"
        ? []
        : [
            {
              label: t("Duplicate Track"),
              onSelect: () =>
                void send({ type: "track.duplicate", id: track.id }).then((r) => {
                  if (r.ok) onChoose?.(r.id);
                  else onNotice(r.error);
                }),
            },
          ]),
      { label: t("Move Up"), shortcut: "Alt+↑", disabled: neighbourMove(all, track.id, -1) === null, onSelect: () => move(-1) },
      { label: t("Move Down"), shortcut: "Alt+↓", disabled: neighbourMove(all, track.id, 1) === null, onSelect: () => move(1) },
      ...(() => {
        const items = folderItems();
        return items.length ? [{ separator: true as const }, ...items] : [];
      })(),
      // A track's setup as a template (+ Track adds it): not folders or buses.
      ...(isFolder || track.kind === "bus"
        ? []
        : [
            { separator: true as const },
            { label: t("Save as Track Template…"), onSelect: () => setSavingTemplate(true) },
            // Its sound on a new audio track below it (mixing step 8); this one is muted and kept.
            {
              label: t("Bounce in Place"),
              disabled: track.clips.length === 0,
              onSelect: () => {
                onNotice(t("Bouncing {name}…", { name: track.name }));
                send({ type: "track.bounce", id: track.id }).then((r) => onNotice(r.ok ? t("{name} bounced to a new track (the original is muted).", { name: track.name }) : r.error));
              },
            },
            // Plays a rendered file of its sound in place of its instrument and effects (mixing step 8).
            track.frozen
              ? { label: t("Unfreeze Track"), onSelect: () => unfreeze() }
              : {
                  label: t("Freeze Track"),
                  disabled: track.clips.length === 0 || !!track.freezing,
                  onSelect: () => {
                    onNotice(t("Freezing {name}…", { name: track.name }));
                    send({ type: "track.freeze", id: track.id }).then((r) =>
                      onNotice(r.ok ? t("{name} is frozen: it plays its rendered sound, and its clips and effects are locked.", { name: track.name }) : r.error),
                    );
                  },
                },
          ]),
    ];
  }

  function unfreeze() {
    send({ type: "track.unfreeze", id: track.id }).then((r) => onNotice(r.ok ? t("{name} plays live again.", { name: track.name }) : r.error));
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
        <span className="sr-only">{t("Input for {name}", { name: track.name })}</span>
        <select value={track.input ?? ""} onChange={(e) => send({ type: "track.setInput", id: track.id, input: e.target.value }).then(report)}>
          <option value="">{t("No input")}</option>
          {inputs.map((input) => (
            <option key={input.id} value={input.id}>
              {input.name}
              {input.channels === 2 ? t(" (stereo)") : ""}
            </option>
          ))}
        </select>
      </label>
      <button
        type="button"
        className="toggle toggle-monitor"
        aria-pressed={!!track.monitor}
        aria-label={t("Hear the input of {name} while armed", { name: track.name })}
        title={track.monitor ? t("Monitoring: you hear the input while armed") : t("Not monitoring (use this if you listen through your interface)")}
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
export function VoiceRow({ track, onNotice, find }: {
  track: Pick<TrackState, "id" | "vocal">;
  onNotice: (message: string) => void;
  /** Lets "2 lyrics missing" show their notes. */
  find?: FindNotes;
}) {
  const vocal = track.vocal!;

  if (!vocal.voice) {
    return (
      <div className="track-voice">
        <TrackVoiceButton
          trackId={track.id}
          voice={null}
          className="track-voice-choose"
          title={t("Choose a voice folder: a UTAU voicebank (with oto.ini) or a DiffSinger voice (with dsconfig.yaml)")}
          onNotice={onNotice}
        >
          {t("Choose voice…")}
        </TrackVoiceButton>
      </div>
    );
  }

  if (vocal.voice.kind === "diffsinger") return <DiffSingerVoiceRow vocal={vocal} voice={vocal.voice} trackId={track.id} onNotice={onNotice} find={find} />;

  const rendering = vocal.rendered < vocal.phrases;
  const missing = vocal.missing.length;

  return (
    <div className="track-voice">
      <TrackVoiceButton
        trackId={track.id}
        voice={vocal.voice}
        className="track-voice-name"
        title={vocal.voice.error ?? `${vocal.voice.path}\n${t("Click to choose another voice")}`}
        onNotice={onNotice}
      >
        <VoicePicture path={vocal.voice.path} />
        <span className="track-voice-name-text">{vocal.voice.error ? t("{name} (not found)", { name: vocal.voice.name }) : vocal.voice.name}</span>
      </TrackVoiceButton>
      {!vocal.voice.error && rendering && (
        <span className="track-voice-status" role="status" data-busy="true">
          {t("Rendering {done}/{all}", { done: vocal.rendered, all: vocal.phrases })}
        </span>
      )}
      {!vocal.voice.error && !rendering && missing > 0 && (
        <MissingLyrics missing={vocal.missing} find={find} why={t("No sound in this voicebank for: {lyrics}. Sung on its vowel instead.", { lyrics: vocal.missing.join(", ") })} />
      )}
    </div>
  );
}

/** A DiffSinger voice: its name, and what it still needs (a vocoder), how its rendering is going,
    or why a phrase couldn't be sung. One status at a time: the header is narrow. */
function DiffSingerVoiceRow({
  vocal,
  voice,
  trackId,
  onNotice,
  find,
}: {
  vocal: VocalState;
  voice: DiffSingerVoice;
  trackId: string;
  onNotice: (message: string) => void;
  find?: FindNotes;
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
      <TrackVoiceButton
        trackId={trackId}
        voice={voice}
        className="track-voice-name"
        title={voice.error ?? `${voice.path}\n${t("Click to choose another voice")}`}
        onNotice={onNotice}
      >
        <VoicePicture path={voice.path} />
        <span className="track-voice-name-text">{voice.error ? t("{name} (can't load)", { name: voice.name }) : voice.name}</span>
      </TrackVoiceButton>
      {/* The kind, when nothing else needs the room (only DiffSinger voices need a vocoder anyway). */}
      {ready && !rendering && !problem && missing === 0 && <span className="track-voice-kind">DiffSinger</span>}
      {!voice.error && vocoderError !== null && (
        <button
          type="button"
          className="track-voice-choose"
          data-warning="true"
          onClick={chooseVocoders}
          title={`${vocoderError}\n${t("Click to choose the folder your DiffSinger vocoders are in.")}`}
        >
          {t("Needs vocoder…")}
        </button>
      )}
      {rendering && (
        <span className="track-voice-status" role="status" data-busy="true">
          {t("Rendering {done}/{all}", { done: vocal.rendered, all: vocal.phrases })}
        </span>
      )}
      {problem && (
        <span className="track-voice-status" data-warning="true" title={`${problem}\n${t("Label tries that phrase again shortly.")}`}>
          {t("Couldn't sing")}
        </span>
      )}
      {missing > 0 && (
        <MissingLyrics missing={vocal.missing} find={find} why={t("This voice's dictionary has no pronunciation for: {lyrics}. Sung as silence.", { lyrics: vocal.missing.join(", ") })} />
      )}
    </div>
  );
}
