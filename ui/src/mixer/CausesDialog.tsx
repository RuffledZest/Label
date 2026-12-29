import { useCallback, useEffect, useRef, useState, useSyncExternalStore } from "react";
import { barAt, beatAt, type Grid } from "../arrange/time";
import { on, send } from "../bridge/client";
import type { CauseFinding, ProjectState } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";
import { useIsPlaying } from "../state/transport";
import { askWhatCauses, barLength, causesAsked, changeText, complaint, SLIGHT, verdict } from "./causes";
import "./causes.css";

/** "What's Causing This?…": which tracks make the range (or the song) too loud, boomy, muddy or harsh, by how
    the mix would measure without each of them. */
export function CausesDialog({ project }: { project: ProjectState }) {
  return useSyncExternalStore(causesAsked.subscribe, causesAsked.current) ? <Causes project={project} /> : null;
}

type Phase = { kind: "working"; progress: number } | { kind: "failed"; error: string } | { kind: "found"; findings: CauseFinding[] };

function Causes({ project }: { project: ProjectState }) {
  const [phase, setPhase] = useState<Phase>({ kind: "working", progress: 0 });
  const [shown, setShown] = useState<CauseFinding["id"]>("peak");
  // What was measured: the range can't change while this is open, but keep what the figures are about.
  const [range] = useState(project.range);
  const asked = useRef(0);

  const measure = useCallback(async () => {
    const mine = ++asked.current;
    setPhase({ kind: "working", progress: 0 });
    const r = await send({ type: "project.measure", what: "causes", ...(range ? { from: range.start, to: range.end } : {}) });
    if (mine !== asked.current) return;
    setPhase(r.ok ? { kind: "found", findings: r.causes ?? [] } : { kind: "failed", error: r.error });
  }, [range]);

  useEffect(() => {
    void measure();
    return () => void asked.current++;
  }, [measure]);
  useEffect(() => on("export.progress", ({ progress }) => setPhase((p) => (p.kind === "working" ? { ...p, progress } : p))), []);

  const close = () => {
    if (phase.kind === "working") void send({ type: "project.cancelExport" });
    askWhatCauses(false);
  };

  const grid: Grid = project;
  const bar = (seconds: number) => barAt(grid, beatAt(grid, seconds)).bar;
  const [from, to] = range ? [bar(range.start), bar(Math.max(range.start, range.end - 0.001))] : [0, 0];
  const about = !range ? t("The whole song") : from === to ? t("Bar {bar}", { bar: from }) : t("Bars {from} to {to}", { from, to });
  const finding = phase.kind === "found" ? phase.findings.find((f) => f.id === shown) : undefined;

  return (
    <Dialog
      title={t("What's Causing This?")}
      className="causes-dialog"
      onCancel={close}
      actions={[
        ...(phase.kind === "working" ? [] : [{ label: t("Measure Again"), onClick: () => void measure() }]),
        phase.kind === "working" ? { label: t("Cancel"), onClick: close } : { label: t("Done"), kind: "primary" as const, onClick: close },
      ]}
    >
      <p>{about}{range ? "" : ` · ${t("To look at one part, set a range on the ruler first.")}`}</p>
      {phase.kind === "working" && (
        <div className="causes-working" role="status">
          <p>{t("Listening to each track by itself…")}</p>
          <div className="export-progress" role="progressbar" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(phase.progress * 100)}>
            <div className="export-progress-fill" style={{ transform: `scaleX(${phase.progress})` }} />
          </div>
        </div>
      )}
      {phase.kind === "failed" && <p className="causes-verdict" role="alert">{phase.error}</p>}
      {phase.kind === "found" && (
        <>
          <div className="causes-kinds" role="group" aria-label={t("What sounds wrong")}>
            {phase.findings.map((f) => (
              <button key={f.id} type="button" aria-pressed={f.id === shown} onClick={() => setShown(f.id)}>
                {complaint(f.id)}
              </button>
            ))}
          </div>
          {finding && <Finding finding={finding} project={project} bar={bar} />}
        </>
      )}
    </Dialog>
  );
}

function Finding({ finding, project, bar }: { finding: CauseFinding; project: ProjectState; bar: (seconds: number) => number }) {
  const playing = useIsPlaying();
  return (
    <>
      <p className="causes-verdict" role="status">{verdict(finding)}</p>
      <p className="causes-where">
        {finding.id === "peak"
          ? t("The highest peak is {db} dB, in bar {bar}. The master's effects aren't counted.", { db: finding.db.toFixed(1), bar: bar(finding.at ?? 0) })
          : t("From {low} to {high} Hz. The master's effects aren't counted.", { low: finding.lowHz ?? 0, high: finding.highHz ?? 0 })}
      </p>
      <div className="causes-head">
        <span>{t("Without the track, the mix changes by")}</span>
        <button type="button" className="causes-play" onClick={() => void send({ type: playing ? "transport.stop" : "transport.play" })}>
          {playing ? t("Stop") : t("Play")}
        </button>
      </div>
      <ul className="causes-tracks">
        {finding.tracks.map((x) => {
          const track = project.tracks.find((y) => y.id === x.trackId);
          return (
            <li key={x.trackId} data-slight={Math.abs(x.without) < SLIGHT} style={{ "--track-colour": track?.colour } as React.CSSProperties}>
              <span className="causes-name" title={x.name}>{x.name}</span>
              <span className="causes-bar" aria-hidden="true">
                <span data-louder={x.without < 0} style={{ transform: `scaleX(${barLength(x.without, finding)})` }} />
              </span>
              <span className="causes-db">{changeText(x.without)}</span>
              <button
                type="button"
                aria-pressed={!!track?.mute}
                aria-label={t("Mute {name}", { name: x.name })}
                disabled={!track}
                onClick={() => track && void send({ type: "track.setMute", id: track.id, on: !track.mute })}
              >
                {t("Mute")}
              </button>
            </li>
          );
        })}
      </ul>
    </>
  );
}
