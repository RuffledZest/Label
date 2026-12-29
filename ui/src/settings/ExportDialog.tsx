import { useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import type { ExportedFile, TrackState } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { pieces, t } from "../i18n/i18n";
import { formatClock } from "../arrange/time";
import { advice, formatLufs, TARGETS, TRUE_PEAK_CEILING } from "./loudness";
import { MP3_KBPS, MP3_RATES, RATES, startOptions, TAILS, type ExportOptions, type Format } from "./exportOptions";
import "./settings.css";

type What = "song" | "range" | "sections" | "stems" | "folderStems";

type Phase =
  | { kind: "settings" }
  | { kind: "running"; progress: number; measuring: boolean; singing?: { sung: number; phrases: number } }
  | { kind: "done"; path: string; files: ExportedFile[]; what: What }
  | { kind: "measured"; files: ExportedFile[]; range: boolean }
  | { kind: "error"; message: string };

const kHz = (rate: number) => `${(rate / 1000).toLocaleString(undefined, { maximumFractionDigits: 1 })} kHz`;

/** Tracks and buses that get a stem (Exporter::stemTracks, but for buses nothing feeds). */
const stemTracks = (tracks: TrackState[]) =>
  tracks.filter((x) => x.kind !== "folder" && !x.mute && !tracks.find((f) => f.id === x.parent)?.mute && (x.kind === "bus" || x.clips.length > 0));

/** File → Export: render the song, its range, a file per section, or stems to WAV, FLAC or MP3 in the background, then
    report how loud each file came out. */
export function ExportDialog({ onClose, deviceRate, range, sections, tracks }: {
  onClose: () => void;
  deviceRate: number | null;
  /** The ruler range, if one is set (seconds). */
  range: { start: number; end: number } | null;
  /** How many markers the song has: each starts a section. */
  sections: number;
  tracks: TrackState[];
}) {
  const [what, setWhat] = useState<What>("song");
  const stems = what === "stems" || what === "folderStems";
  /** Tracks left out of the stems. */
  const [leftOut, setLeftOut] = useState<string[]>([]);
  const candidates = stemTracks(tracks);
  const chosen = candidates.filter((x) => !leftOut.includes(x.id));
  const [options, setOptions] = useState<ExportOptions>(() => startOptions(null, deviceRate));
  const { format, bitDepth, mp3Kbps, sampleRate, mono, tail, target } = options;
  const set = (values: Partial<ExportOptions>) => setOptions((o) => ({ ...o, ...values }));
  const [tags, setTags] = useState({ title: "", artist: "", album: "" });
  const [phase, setPhase] = useState<Phase>({ kind: "settings" });

  useEffect(() => {
    void send({ type: "project.exportTags" }).then((r) => {
      if (!r.ok) return;
      setTags((now) => ({ ...now, title: now.title || r.title, artist: now.artist || r.artist }));
      if (r.last) setOptions(startOptions(r.last, deviceRate));
    });
    // Once, when it opens: not again if the device changes meanwhile.
  }, []);

  useEffect(() => on("export.progress", ({ progress, sung, phrases }) => setPhase((p) => (p.kind === "running" ? { ...p, progress, singing: phrases && sung !== undefined && sung < phrases ? { sung, phrases } : undefined } : p))), []);

  // FLAC has no 32-bit float.
  useEffect(() => {
    if (format === "flac" && bitDepth === 32) set({ bitDepth: 24 });
  }, [format, bitDepth]);

  // MP3 has no 88.2 or 96 kHz.
  const rates = format === "mp3" ? MP3_RATES : RATES;
  useEffect(() => {
    if (!rates.includes(sampleRate)) set({ sampleRate: 48000 });
  }, [rates, sampleRate]);

  // The range can go away while the dialog is open.
  useEffect(() => {
    if ((what === "range" && !range) || (what === "sections" && !sections)) setWhat("song");
  }, [what, range, sections]);

  const start = async () => {
    setPhase({ kind: "running", progress: 0, measuring: false });
    // Stems keep the mix's levels: normalised one by one, they wouldn't add up to the song.
    const lufs = stems ? undefined : TARGETS.find((x) => x.id === target)?.lufs;
    const reply = await send({
      type: "project.export",
      format,
      bitDepth,
      ...(format === "mp3" ? { mp3Kbps } : {}),
      sampleRate,
      mono,
      tail,
      what,
      tags,
      remember: options,
      ...(stems && chosen.length < candidates.length ? { trackIds: chosen.map((x) => x.id) } : {}),
      ...(lufs !== undefined ? { loudness: lufs, truePeak: TRUE_PEAK_CEILING } : {}),
    });
    if (!reply.ok) setPhase({ kind: "error", message: reply.error });
    else if (reply.cancelled || !reply.path) setPhase({ kind: "settings" });
    else setPhase({ kind: "done", path: reply.path, files: reply.files ?? [], what });
  };

  /** How loud it comes out as mixed, without writing a file. */
  const measure = async () => {
    setPhase({ kind: "running", progress: 0, measuring: true });
    const reply = await send({ type: "project.export", format: "wav", bitDepth: 32, sampleRate, mono, tail, what, measure: true });
    if (!reply.ok) setPhase({ kind: "error", message: reply.error });
    else setPhase({ kind: "measured", files: reply.files ?? [], range: what === "range" });
  };

  if (phase.kind === "running") {
    // The vocals come first (at full quality), then the song.
    const { singing } = phase;
    const done = singing ? singing.sung / singing.phrases : phase.progress;
    return (
      <Dialog title={phase.measuring ? t("Measuring…") : t("Exporting…")} actions={[{ label: t("Cancel"), onClick: () => send({ type: "project.cancelExport" }) }]}>
        <div className="export-progress" role="progressbar" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(done * 100)}>
          <div className="export-progress-fill" style={{ transform: `scaleX(${done})` }} />
        </div>
        <p className="settings-note export-note">
          {singing
            ? t("Singing the vocals first: {sung} of {phrases} phrases.", { sung: singing.sung, phrases: singing.phrases })
            : t("{percent}%. You can keep working while it renders.", { percent: Math.round(phase.progress * 100) })}
        </p>
      </Dialog>
    );
  }

  if (phase.kind === "done") return <Report phase={phase} onClose={onClose} />;
  if (phase.kind === "measured") return <Measured files={phase.files} range={phase.range} onBack={() => setPhase({ kind: "settings" })} onClose={onClose} />;

  return (
    <Dialog
      title={t("Export")}
      onCancel={onClose}
      actions={[
        { label: t("Cancel"), onClick: onClose },
        { label: stems || what === "sections" ? t("Choose Folder…") : t("Export…"), kind: "primary", onClick: start, disabled: stems && candidates.length > 0 && chosen.length === 0 },
      ]}
    >
      <div className="settings-form">
        <label className="settings-row">
          <span>{t("Export")}</span>
          <select value={what} onChange={(e) => setWhat(e.target.value as What)}>
            <option value="song">{t("The whole song")}</option>
            <option value="range" disabled={!range}>
              {range ? t("The range ({start} – {end})", { start: formatClock(range.start), end: formatClock(range.end) }) : t("The range (set one on the ruler first)")}
            </option>
            <option value="sections" disabled={!sections}>
              {sections ? t("Sections: a file from each marker to the next") : t("Sections (place markers first)")}
            </option>
            <option value="stems">{t("Stems: a file per track and bus")}</option>
            <option value="folderStems">{t("Stems by folder: a file per folder, track and bus")}</option>
          </select>
        </label>
        <p className="settings-note">
          {what === "song" && t("Up to the end marker if you placed one, or past the last clip by the time below, so reverbs and note releases finish.")}
          {what === "range" && t("Exactly the range on the ruler, with what still sounds from before it.")}
          {what === "sections" && t("The full mix, cut exactly at the markers and numbered in order. The last one runs to the end of the song. They go in a new folder.")}
          {what === "stems" &&
            t("Each track's own sound (not its sends) and each bus, without the master's effects. Played together they make the song. They go in a new folder.")}
          {what === "folderStems" &&
            t("Each folder's tracks together, through the folder's fader; each track outside a folder and each bus on its own. Without the master's effects. Played together they make the song. They go in a new folder.")}
        </p>
        {stems && candidates.length > 1 && (
          <details className="export-tracks">
            <summary>{chosen.length === candidates.length ? t("Every track") : t("{count} of {all} tracks", { count: chosen.length, all: candidates.length })}</summary>
            <div role="group" aria-label={t("Tracks to export")}>
              {candidates.map((x) => (
                <label key={x.id} className="settings-check">
                  <input type="checkbox" checked={!leftOut.includes(x.id)}
                    onChange={(e) => setLeftOut(e.target.checked ? leftOut.filter((id) => id !== x.id) : [...leftOut, x.id])} />
                  <span>{x.name}</span>
                </label>
              ))}
            </div>
          </details>
        )}
        {what !== "range" && (
          <label className="settings-row" title={t("For a song without an end marker: one that has it stops exactly there")}>
            <span>{t("After the last clip")}</span>
            <select value={tail} onChange={(e) => set({ tail: Number(e.target.value) })}>
              {TAILS.map((s) => (
                <option key={s} value={s}>
                  {s === 0 ? t("Nothing (cut there)") : s === 1 ? t("1 second") : t("{count} seconds", { count: s })}
                </option>
              ))}
            </select>
          </label>
        )}
        <label className="settings-row">
          <span>{t("Format")}</span>
          <select value={format} onChange={(e) => set({ format: e.target.value as Format })}>
            <option value="wav">{t("WAV (uncompressed)")}</option>
            <option value="flac">{t("FLAC (lossless, smaller)")}</option>
            <option value="mp3">{t("MP3 (for sharing, smallest)")}</option>
          </select>
        </label>
        {format === "mp3" ? (
          <label className="settings-row">
            <span>{t("Quality")}</span>
            <select value={mp3Kbps} onChange={(e) => set({ mp3Kbps: Number(e.target.value) })}>
              {MP3_KBPS.map((k) => (
                <option key={k} value={k}>
                  {k === 320 ? t("{rate} kb/s (best)", { rate: k }) : k === 128 ? t("{rate} kb/s (smallest)", { rate: k }) : `${k} kb/s`}
                </option>
              ))}
            </select>
          </label>
        ) : (
          <label className="settings-row">
            <span>{t("Bit depth")}</span>
            <select value={bitDepth} onChange={(e) => set({ bitDepth: Number(e.target.value) })}>
              <option value={16}>{t("16-bit (CD)")}</option>
              <option value={24}>{t("24-bit")}</option>
              {format === "wav" && <option value={32}>{t("32-bit float")}</option>}
            </select>
          </label>
        )}
        <label className="settings-row">
          <span>{t("Sample rate")}</span>
          <select value={sampleRate} onChange={(e) => set({ sampleRate: Number(e.target.value) })}>
            {rates.map((r) => (
              <option key={r} value={r}>
                {kHz(r)}
              </option>
            ))}
          </select>
        </label>
        <label className="settings-row">
          <span>{t("Channels")}</span>
          <select value={mono ? "mono" : "stereo"} onChange={(e) => set({ mono: e.target.value === "mono" })}>
            <option value="stereo">{t("Stereo")}</option>
            <option value="mono">{t("Mono (left and right together)")}</option>
          </select>
        </label>
        <label className="settings-row">
          <span>{t("Loudness")}</span>
          <select value={stems ? "none" : target} disabled={stems} onChange={(e) => set({ target: e.target.value })}>
            <option value="none">{t("As mixed")}</option>
            {TARGETS.map((x) => (
              <option key={x.id} value={x.id}>
                {t(x.label)}
              </option>
            ))}
          </select>
        </label>
        <p className="settings-note">
          {stems
            ? t("Stems keep the levels of the mix, so together they still make the song.")
            : target === "none"
              ? t("The level you mixed at. The report afterwards shows how loud it is.")
              : t("Turned up or down to the level of {where}. Peaks stay under −1 dBTP, so a very dynamic song can come out a little quieter.", { where: t(TARGETS.find((x) => x.id === target)!.where) })}
        </p>
        <details className="export-tracks export-tags">
          <summary>{[tags.title.trim(), tags.artist.trim()].filter(Boolean).join(" · ") || t("Title and artist")}</summary>
          <div role="group" aria-label={t("Title and artist")}>
            {([["title", t("Title")], ["artist", t("Artist")], ["album", t("Album")]] as const).map(([key, name]) => (
              <label key={key}>
                <span>{name}</span>
                <input type="text" value={tags[key]} spellCheck={false} onChange={(e) => setTags({ ...tags, [key]: e.target.value })} />
              </label>
            ))}
          </div>
        </details>
        <p className="settings-note">{t("Written in the file, for music players to show.")}</p>
        {!stems && what !== "sections" && (
          <button type="button" className="settings-button export-measure" onClick={measure} title={t("Renders it without saving a file, and says how loud it is and how high its peaks go")}>
            {t("Measure Loudness")}
          </button>
        )}
        {phase.kind === "error" && (
          <p className="settings-error" role="alert">
            {phase.message}
          </p>
        )}
      </div>
    </Dialog>
  );
}

/** After an export: what was written and how loud it is. */
function Report({ phase, onClose }: { phase: Extract<Phase, { kind: "done" }>; onClose: () => void }) {
  const name = phase.path.split(/[\\/]/).pop();
  const sections = phase.what === "sections";
  const several = phase.what !== "song" && phase.what !== "range";
  const single = !several && phase.files.length === 1 ? phase.files[0] : null;

  return (
    <Dialog
      title={t("Export finished")}
      onCancel={onClose}
      actions={[
        { label: t("Show in Folder"), onClick: () => send({ type: "app.reveal", path: phase.path }) },
        { label: t("Done"), kind: "primary", onClick: onClose },
      ]}
    >
      <div className="settings-form export-report">
        <p>
          {pieces(sections ? "Saved {count} sections in {name}." : several ? "Saved {count} stems in {name}." : "Saved {name}.").map((p, i) =>
            typeof p === "string" ? p : p.slot === "count" ? phase.files.length : <strong key={i}>{name}</strong>,
          )}
        </p>
        {phase.files.length > 0 && (
          <LoudnessTable files={phase.files} label={several ? (sections ? t("Section") : t("Stem")) : undefined} />
        )}
        {single &&
          advice(single.lufs, single.truePeak).map((line) => (
            <p key={line} className="settings-note export-note">
              {line}
            </p>
          ))}
      </div>
    </Dialog>
  );
}

/** label: what each file is, when there are several. */
function LoudnessTable({ files, label }: { files: ExportedFile[]; label?: string }) {
  return (
    <table className="loudness-table">
      <thead>
        <tr>
          {label && <th scope="col">{label}</th>}
          <th scope="col" title={t("Integrated loudness: how loud it sounds overall (EBU R128)")}>{t("Loudness")}</th>
          <th scope="col" title={t("The highest point of the waveform, between samples too")}>{t("True peak")}</th>
          <th scope="col" title={t("How much the loudness varies (EBU Tech 3342)")}>{t("Range")}</th>
        </tr>
      </thead>
      <tbody>
        {files.map((f) => (
          <tr key={f.path || f.name}>
            {label && <th scope="row">{f.name}</th>}
            <td>{formatLufs(f.lufs)} LUFS</td>
            <td data-warn={f.truePeak !== null && f.truePeak > TRUE_PEAK_CEILING}>{formatLufs(f.truePeak)} dBTP</td>
            <td>{f.range === null ? "—" : `${f.range.toFixed(1)} LU`}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

/** After Measure Loudness: how loud the song or range is as mixed. No file was written. */
function Measured({ files, range, onBack, onClose }: { files: ExportedFile[]; range: boolean; onBack: () => void; onClose: () => void }) {
  return (
    <Dialog
      title={range ? t("Loudness of the range") : t("Loudness of the song")}
      onCancel={onClose}
      actions={[
        { label: t("Close"), onClick: onClose },
        { label: t("Back to Export"), kind: "primary", onClick: onBack },
      ]}
    >
      <div className="settings-form export-report">
        {files.length > 0 && <LoudnessTable files={files} />}
        {files.slice(0, 1).flatMap((f) => advice(f.lufs, f.truePeak)).map((line) => (
          <p key={line} className="settings-note export-note">
            {line}
          </p>
        ))}
        <p className="settings-note export-note">{t("As mixed. No file was saved.")}</p>
      </div>
    </Dialog>
  );
}
