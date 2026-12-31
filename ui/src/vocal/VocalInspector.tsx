import { Range } from "../components/Range";
import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import type { Note } from "../bridge/protocol";
import type { EditorTrack } from "../pianoroll/PianoRoll";
import { VoiceRow } from "../arrange/TrackHeader";
import type { FindNotes } from "./MissingLyrics";
import { languageChoices, languageName } from "./languages";

type Props = {
  track: EditorTrack;
  notes: Note[];
  /** Indices of the selected notes. */
  selected: Set<number>;
  secondsPerBeat: number;
  /** Shows a change while a slider moves (not saved yet). */
  onPreview: (notes: Note[]) => void;
  onCommit: (notes: Note[], action: string) => void;
  /** Shows the voice and lets it be changed here too (Label; the plugin has it in its bar). */
  voice?: { onNotice: (message: string) => void; find?: FindNotes };
};

type Field = "vibratoDepth" | "vibratoRate" | "vibratoDelay" | "glide";

/** Label's automatic values (engine/vocal/utau/Synthesizer.cpp: basePitchAt, pitchAt), shown when a
    note doesn't set its own. */
function automatic(field: Field, note: Note, previous: Note | undefined, secondsPerBeat: number, strength: number) {
  const length = note.length * secondsPerBeat;
  switch (field) {
    case "vibratoDepth":
      return length >= 0.45 ? 0.22 * strength : 0;
    case "vibratoRate":
      return 5.6;
    case "vibratoDelay":
      return Math.min(0.3, 0.5 * length);
    case "glide": {
      if (!previous || previous.pitch === note.pitch) return 0;
      return (Math.min(0.05, 0.3 * previous.length * secondsPerBeat) + Math.min(0.08, 0.3 * length)) * strength;
    }
  }
}

const FIELDS: { field: Field; label: string; min: number; max: number; step: number; format: (v: number) => string }[] = [
  { field: "vibratoDepth", label: "Vibrato depth", min: 0, max: 1.5, step: 0.01, format: (v) => `±${v.toFixed(2)} st` },
  { field: "vibratoRate", label: "Vibrato rate", min: 3, max: 9, step: 0.1, format: (v) => `${v.toFixed(1)} Hz` },
  { field: "vibratoDelay", label: "Vibrato delay", min: 0, max: 1.5, step: 0.01, format: (v) => `${Math.round(v * 1000)} ms` },
  { field: "glide", label: "Glide in", min: 0, max: 0.5, step: 0.005, format: (v) => `${Math.round(v * 1000)} ms` },
];

/**
 * The Vocal Editor's side panel: the track's auto-pitch strength, and how the selected notes are
 * sung (vibrato and the glide into each note). A value the user hasn't set shows Label's
 * automatic choice, marked t("Auto").
 */
export function VocalInspector({ track, notes, selected, secondsPerBeat, onPreview, onCommit, voice }: Props) {
  const strength = track.vocal?.expression ?? 1;
  const diffSinger = track.vocal?.voice?.kind === "diffsinger";
  const indices = [...selected].filter((i) => notes[i]).sort((a, b) => notes[a].start - notes[b].start);
  const byTime = notes.map((_, i) => i).sort((a, b) => notes[a].start - notes[b].start);
  const previousOf = (i: number) => {
    const at = byTime.indexOf(i);
    return at > 0 ? notes[byTime[at - 1]] : undefined;
  };

  /** The selection with one field set (undefined: back to automatic). */
  const withField = (field: Field, value: number | undefined) =>
    notes.map((n, i) => {
      if (!selected.has(i)) return n;
      const next = { ...n };
      if (value === undefined) delete next[field];
      else next[field] = value;
      return next;
    });

  const languages = languageChoices(track.vocal?.voice?.kind === "diffsinger" ? track.vocal.voice.languages : undefined, track.vocal?.language ?? "ja");
  const anySet = indices.some((i) => FIELDS.some(({ field }) => notes[i][field] !== undefined));

  return (
    <aside className="pr-inspector" aria-label={t("Vocal settings")}>
      <section>
        <h3>{t("Track")}</h3>
        {voice && track.vocal && (
          <div className="pr-voice">
            <span className="pr-slider-label">{t("Voice")}</span>
            <VoiceRow track={track} onNotice={voice.onNotice} find={voice.find} />
          </div>
        )}
        <div className="pr-language">
          <span className="pr-slider-label">{t("Lyrics")}</span>
          {languages.length > 2 ? (
            <select
              aria-label={t("Lyrics language")}
              value={track.vocal?.language ?? "ja"}
              onChange={(e) => send({ type: "vocal.setLanguage", trackId: track.id, language: e.currentTarget.value })}
            >
              {languages.map((language) => (
                <option key={language} value={language}>
                  {languageName(language)}
                </option>
              ))}
            </select>
          ) : (
            <div className="pr-segmented" role="radiogroup" aria-label={t("Lyrics language")}>
              {languages.map((language) => (
                <button
                  key={language}
                  type="button"
                  role="radio"
                  aria-checked={(track.vocal?.language ?? "ja") === language}
                  onClick={() => send({ type: "vocal.setLanguage", trackId: track.id, language })}
                >
                  {languageName(language)}
                </button>
              ))}
            </div>
          )}
          {track.vocal?.language === "en" && (
            <span className="pr-slider-hint">{t("One word per note; “+” notes carry its further syllables. An English voice (an ARPAsing UTAU voicebank or an English DiffSinger voice) sings its own English sounds; a Japanese voicebank uses its Japanese ones.")}</span>
          )}
        </div>
        <StrengthSlider trackId={track.id} value={strength} diffSinger={diffSinger} />
      </section>

      <section>
        <h3>{indices.length === 0 ? t("Note") : indices.length === 1 ? t("Note “{lyric}”", { lyric: notes[indices[0]].lyric ?? "" }) : t("{count} notes", { count: indices.length })}</h3>
        {indices.length === 0 ? (
          <p className="pr-inspector-empty">
            {diffSinger
              ? t("A DiffSinger voice sings its own vibrato and glides; reshape them with the pitch pen (P).")
              : t("Select notes to shape their vibrato and glide.")}
          </p>
        ) : (
          <>
            {FIELDS.map(({ field, label, min, max, step, format }) => {
              const own = indices.map((i) => notes[i][field]);
              const isAuto = own.every((v) => v === undefined);
              const lead = indices[0];
              const value = own.find((v) => v !== undefined) ?? automatic(field, notes[lead], previousOf(lead), secondsPerBeat, strength);
              const mixed = new Set(own.map((v, k) => v ?? automatic(field, notes[indices[k]], previousOf(indices[k]), secondsPerBeat, strength).toFixed(3))).size > 1;
              return (
                <Slider
                  key={field}
                  label={t(label)}
                  min={min}
                  max={max}
                  step={step}
                  value={value}
                  text={mixed ? t("Mixed") : format(value)}
                  auto={isAuto}
                  onInput={(v) => onPreview(withField(field, v))}
                  onCommit={(v) => onCommit(withField(field, v), `Change ${label}`)}
                  onReset={isAuto ? undefined : () => onCommit(withField(field, undefined), `Automatic ${label}`)}
                />
              );
            })}
            <button
              type="button"
              className="text-button pr-inspector-reset"
              disabled={!anySet}
              onClick={() => onCommit(FIELDS.reduce((acc, { field }) => acc.map((n, i) => {
                if (!selected.has(i)) return n;
                const next = { ...n };
                delete next[field];
                return next;
              }), notes), "Automatic Expression")}
            >
              {t("Reset to automatic")}
            </button>
          </>
        )}
      </section>
    </aside>
  );
}

/** A labelled range input that previews while dragging and commits once on release. */
function Slider(props: {
  label: string;
  min: number;
  max: number;
  step: number;
  value: number;
  text: string;
  auto: boolean;
  onInput: (value: number) => void;
  onCommit: (value: number) => void;
  onReset?: () => void;
}) {
  const [live, setLive] = useState<number | null>(null);
  const pending = useRef<number | null>(null);
  const commit = () => {
    if (pending.current === null) return;
    props.onCommit(pending.current);
    pending.current = null;
    setLive(null);
  };

  return (
    <label className="pr-slider" data-auto={props.auto && live === null}>
      <span className="pr-slider-label">
        {props.label}
        {props.auto && live === null && <span className="pr-auto">{t("Auto")}</span>}
      </span>
      <span className="pr-slider-value">{live === null ? props.text : props.text === t("Mixed") ? "" : props.text}</span>
      <Range
        min={props.min}
        max={props.max}
        step={props.step}
        value={live ?? props.value}
        onChange={(e) => {
          const v = Number(e.currentTarget.value);
          pending.current = v;
          setLive(v);
          props.onInput(v);
        }}
        onPointerUp={commit}
        onKeyUp={commit}
        onBlur={commit}
        onKeyDown={(e) => e.stopPropagation()}
      />
      {props.onReset && (
        <button type="button" className="pr-slider-reset" title={t("Back to automatic")} aria-label={t("{name}: back to automatic", { name: props.label })} onClick={(e) => {
          e.preventDefault();
          props.onReset!();
        }}>
          {t("Auto")}
        </button>
      )}
    </label>
  );
}

/** Auto-pitch strength: 0% flat steps, 100% Label's default, 200% exaggerated. One drag is one undo step. */
function StrengthSlider({ trackId, value, diffSinger }: { trackId: string; value: number; diffSinger: boolean }) {
  const [live, setLive] = useState<number | null>(null);
  const dragging = useRef(false);
  const started = useRef(false); // a drag's first change opens the undo step, the rest join it
  useEffect(() => {
    if (!dragging.current) setLive(null);
  }, [value]);
  const shown = live ?? value;

  const sendValue = (strength: number, gesture: "start" | "update" | "end") => send({ type: "vocal.setExpression", trackId, strength, gesture });

  return (
    <label className="pr-slider">
      <span className="pr-slider-label">{t("Auto pitch")}</span>
      <span className="pr-slider-value">{Math.round(shown * 100)}%</span>
      <Range
        min={0}
        max={2}
        step={0.05}
        value={shown}
        aria-valuetext={`${Math.round(shown * 100)}%: ${shown < 0.05 ? t("flat") : shown < 0.95 ? t("subtle") : shown <= 1.05 ? t("default") : t("expressive")}`}
        onPointerDown={() => {
          dragging.current = true;
          started.current = false;
        }}
        onChange={(e) => {
          const v = Number(e.currentTarget.value);
          setLive(v);
          sendValue(v, dragging.current && started.current ? "update" : "start");
          started.current = dragging.current;
        }}
        onPointerUp={(e) => {
          dragging.current = false;
          if (started.current) sendValue(Number(e.currentTarget.value), "end");
        }}
        onKeyDown={(e) => e.stopPropagation()}
      />
      <span className="pr-slider-hint">
        {diffSinger
          ? t("How expressive the voice's own pitch is: lower sings plainer, 100% and up as it was trained.")
          : t("Glides, vibrato and natural wobble: 0% sings flat steps.")}
      </span>
    </label>
  );
}
