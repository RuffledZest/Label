import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { AutomationLane as Lane, AutomationMode, ProjectState, TrackState } from "../bridge/protocol";
import { Menu, type MenuItem } from "../components/Menu";
import { AUTOMATION_HEIGHT } from "../arrange/layout";
import { snap, type Step } from "../arrange/time";
import {
  addPoint, bendSegment, formatValue, fromUnit, movePoint, removePoint, segmentAt, toFlat, toPoints, toUnit, valueAt, type Point,
} from "./curve";
import { t } from "../i18n/i18n";
import { useAutomatedValue } from "./useAutomatedValue";
import "./automation.css";

/** A lane's name from the engine: Label's own words translated, a plugin's as they are. */
const laneName = (name: string) => (name === "Volume" ? t("Volume") : name === "Pan" ? t("Pan") : name === "Trim" ? t("Trim") : name);

const PAD = 7;            // px between the value range and the lane's edges
const HIT_PX = 7;         // a press this close to a point grabs it
const BEND_PX = 80;       // vertical drag for a full bend
const SAMPLE_PX = 2;      // the curve is drawn from a value every this many px
const MARGIN_PX = 200;    // drawn beyond the visible range, so scrolling doesn't show gaps

type Drag =
  | { kind: "point"; index: number; base: Point[]; grabDt: number; moved: boolean; created: boolean; x: number; y: number }
  | { kind: "bend"; index: number; base: Point[]; y: number; rising: boolean };

type Props = {
  lane: Lane;
  colour: string;
  pxPerSecond: number;
  /** The grid step (points snap to it unless Alt is held). */
  step: Step;
  viewLeft: number;
  viewWidth: number;
  onNotice: (message: string) => void;
};

/**
 * One automation lane under a track: the curve, drawn as Tracktion plays it, and its points.
 * Click to add a point (drag to place it), drag a point to move it, double-click or Delete to
 * remove it, Shift-drag a line to bend it. Alt: off the grid.
 */
export function AutomationLane({ lane, colour, pxPerSecond, step, viewLeft, viewWidth, onNotice }: Props) {
  const ref = useRef<HTMLDivElement>(null);
  const [preview, setPreview] = useState<Point[] | null>(null);
  const [selected, setSelected] = useState<number | null>(null);
  const [dragging, setDragging] = useState<number | null>(null);
  const drag = useRef<Drag | null>(null);
  const justCreated = useRef(0);

  // A new song state means the engine has the edit (or refused it): drop the preview.
  useEffect(() => setPreview(null), [lane.points]);

  const points = preview ?? toPoints(lane.points);
  const height = AUTOMATION_HEIGHT - 1;
  const usable = height - PAD * 2;
  const yOf = (value: number) => PAD + (1 - toUnit(lane, value)) * usable;
  const valueOfY = (y: number) => fromUnit(lane, 1 - (y - PAD) / usable);
  const xOf = (time: number) => time * pxPerSecond;
  const snapTime = (t: number, free: boolean) => (free ? Math.max(0, t) : snap(t, step));

  const commit = (next: Point[], action: string) => {
    setPreview(next);
    send({ type: "automation.setPoints", key: lane.key, points: toFlat(next), action }).then((r) => {
      if (!r.ok) {
        setPreview(null);
        onNotice(r.error);
      }
    });
  };

  const local = (e: { clientX: number; clientY: number }) => {
    const rect = ref.current!.getBoundingClientRect();
    return { x: e.clientX - rect.left, y: e.clientY - rect.top };
  };

  const pointAt = (x: number, y: number) => {
    let best = -1;
    let bestDistance = HIT_PX;
    points.forEach((p, i) => {
      const d = Math.hypot(xOf(p.time) - x, yOf(p.value) - y);
      if (d <= bestDistance) [best, bestDistance] = [i, d];
    });
    return best;
  };

  // ---- Drawing -------------------------------------------------------------------------
  const from = Math.max(0, viewLeft - MARGIN_PX);
  const to = viewLeft + viewWidth + MARGIN_PX;
  let path = "";
  if (points.length === 0) {
    path = `M${from},${yOf(lane.value)}H${to}`;
  } else {
    // A value every few px, plus each point's own x so corners stay sharp.
    const xs: number[] = [];
    for (let x = from; x <= to; x += SAMPLE_PX) xs.push(x);
    for (const p of points) if (xOf(p.time) > from && xOf(p.time) < to) xs.push(xOf(p.time));
    xs.sort((a, b) => a - b);
    path = xs.map((x, i) => `${i ? "L" : "M"}${x.toFixed(1)},${yOf(valueAt(points, x / pxPerSecond, lane.value)).toFixed(1)}`).join("");
  }
  const area = points.length ? `${path}L${to},${height}L${from},${height}Z` : "";
  const shownPoints = points.map((p, i) => ({ p, i })).filter(({ p }) => xOf(p.time) >= from - HIT_PX && xOf(p.time) <= to + HIT_PX);
  const dragged = dragging !== null ? points[dragging] : undefined;

  const removeAt = (index: number) => {
    setSelected(null);
    commit(removePoint(points, index), "Delete Automation Point");
  };

  return (
    <div
      ref={ref}
      className="automation-lane"
      style={{ "--track-colour": colour } as React.CSSProperties}
      data-empty={points.length === 0}
      role="group"
      tabIndex={0}
      aria-label={t("{name} automation, points: {count}. Click to add a point; Delete removes the selected one; arrow keys move it.", { name: laneName(lane.name), count: points.length })}
      onPointerDown={(e) => {
        if (e.button !== 0) return;
        e.stopPropagation(); // not a seek or a selection box on the track lanes
        ref.current?.focus({ preventScroll: true });
        const { x, y } = local(e);
        const time = x / pxPerSecond;
        const hit = pointAt(x, y);
        let d: Drag | null = null;

        if (hit >= 0) {
          d = { kind: "point", index: hit, base: points, grabDt: time - points[hit].time, moved: false, created: false, x, y };
        } else if (e.shiftKey) {
          const segment = segmentAt(points, time);
          if (segment < 0) return;
          d = { kind: "bend", index: segment, base: points, y, rising: points[segment + 1].value > points[segment].value };
        } else {
          const added = addPoint(points, { time: snapTime(time, e.altKey), value: valueOfY(y), curve: 0 });
          setPreview(added.points);
          justCreated.current = performance.now();
          d = { kind: "point", index: added.index, base: added.points, grabDt: 0, moved: true, created: true, x, y };
        }

        drag.current = d;
        if (d.kind === "point") {
          setSelected(d.index);
          setDragging(d.index);
        }
        e.currentTarget.setPointerCapture(e.pointerId);
      }}
      onPointerMove={(e) => {
        const d = drag.current;
        if (!d) return;
        const { x, y } = local(e);
        if (d.kind === "bend") {
          const delta = (d.y - y) / BEND_PX;
          setPreview(bendSegment(d.base, d.index, d.base[d.index].curve + (d.rising ? -delta : delta)));
          return;
        }
        if (!d.moved && Math.hypot(x - d.x, y - d.y) < 3) return;
        d.moved = true;
        const time = snapTime(x / pxPerSecond - d.grabDt, e.altKey);
        setPreview(movePoint(d.base, d.index, time, valueOfY(y)));
      }}
      onPointerUp={() => {
        const d = drag.current;
        drag.current = null;
        setDragging(null);
        if (!d || !preview) return;
        if (d.kind === "bend") return commit(preview, "Bend Automation");
        if (d.created) return commit(preview, "Add Automation Point");
        if (d.moved) commit(preview, "Move Automation Point");
      }}
      onPointerCancel={() => {
        drag.current = null;
        setDragging(null);
        setPreview(null);
      }}
      onDoubleClick={(e) => {
        // The first click of a double-click on empty space made a point; leave that one.
        if (performance.now() - justCreated.current < 450) return;
        const { x, y } = local(e);
        const hit = pointAt(x, y);
        if (hit >= 0) removeAt(hit);
      }}
      onKeyDown={(e) => {
        if (selected === null || selected >= points.length) return;
        const p = points[selected];
        if (e.key === "Delete" || e.key === "Backspace") {
          e.preventDefault();
          e.stopPropagation(); // not "delete the selected clips"
          removeAt(selected);
        } else if (e.key === "ArrowUp" || e.key === "ArrowDown") {
          e.preventDefault();
          e.stopPropagation();
          const nudge = ((lane.max - lane.min) / (e.shiftKey ? 10 : 100)) * (e.key === "ArrowUp" ? 1 : -1);
          commit(movePoint(points, selected, p.time, Math.max(lane.min, Math.min(lane.max, p.value + nudge))), "Move Automation Point");
        } else if (e.key === "Escape") {
          setSelected(null);
        }
      }}
    >
      <svg className="automation-curve" width="100%" height={height} aria-hidden="true">
        {area && <path className="automation-area" d={area} />}
        <path className="automation-line" d={path} data-empty={points.length === 0} />
        {shownPoints.map(({ p, i }) => (
          <circle
            key={i}
            className="automation-point"
            data-selected={i === selected}
            cx={xOf(p.time)}
            cy={yOf(p.value)}
            r={i === dragging ? 5 : 4}
          />
        ))}
      </svg>
      {dragged && (
        <output className="automation-readout" style={{ transform: `translate(${xOf(dragged.time) + 10}px, ${Math.max(2, Math.min(height - 22, yOf(dragged.value) - 11))}px)` }}>
          {formatValue(lane, dragged.value)}
        </output>
      )}
    </div>
  );
}

const MODES: { mode: AutomationMode; label: string; hint: string }[] = [
  { mode: "read", label: "Read", hint: "Plays the curves" },
  { mode: "touch", label: "Touch", hint: "Writes while you hold a control during playback" },
  { mode: "latch", label: "Latch", hint: "Writes from the first touch until playback stops" },
  { mode: "write", label: "Write", hint: "Writes from the start of playback (then Latch)" },
];

/** What lanes belong to: a track, a folder or the master (id "master"). Folders and the master
    have no sends and no mode to choose: their lanes are drawn, not recorded. */
export type AutomationOwner = Pick<TrackState, "id" | "name" | "colour" | "automation" | "sends" | "plugins"> & Partial<Pick<TrackState, "kind">>;

/** Folders and the master: lanes are drawn and played, never recorded live. */
export const drawnOnly = (owner: AutomationOwner) => owner.id === "master" || owner.kind === "folder";

export const MASTER_COLOUR = "#9b9ba4";

export const masterOwner = (project: ProjectState): AutomationOwner => ({
  id: "master",
  name: "Master",
  colour: MASTER_COLOUR,
  automation: project.master.automation,
  sends: [],
  plugins: project.master.plugins,
});

/** Everything on a track that can have a lane: volume, pan, sends, built-in effect parameters, and
    for a third-party plugin (it may have hundreds) the parameters with automation and the one last
    moved in its own window. */
export function automatableOf(track: AutomationOwner, busNames: Map<string, string>): { key: string; label: string }[] {
  const list = [
    { key: track.automation.volume, label: t("Volume") },
    { key: track.automation.pan, label: t("Pan") },
    // Trim: a track without its input stage yet asks for "<id>/trim" (the engine makes it).
    // (Folders and the master have no trim: their automation has no "trim" field.)
    ...(track.automation.trim !== undefined
      ? [{ key: track.automation.trim || `${track.id}/trim`, label: t("Trim") }]
      : []),
    ...track.sends.map((s) => ({ key: s.key, label: t("Send to {bus}", { bus: (s.busId && busNames.get(s.busId)) || t("Bus") }) })),
    ...track.plugins.flatMap((p) =>
      (p.external ? (p.laneParams ?? []) : p.params).map((param) => ({
        key: `${p.id}/${param.id}`,
        label: `${p.name} · ${param.name}${"touched" in param && param.touched ? t(" (last moved)") : ""}`,
      })),
    ),
  ];
  return list.filter((item) => item.key);
}

/** The left side of a lane: what it controls (a menu to switch), the track's mode, add/clear/close. */
export function AutomationHeader({ track, lane, busNames, first, onNotice }: {
  track: AutomationOwner;
  lane: Lane;
  busNames: Map<string, string>;
  /** The track's first open lane carries the track's automation mode. */
  first: boolean;
  onNotice: (message: string) => void;
}) {
  const now = useAutomatedValue(lane.points.length ? lane : undefined);
  const report = (r: { ok: boolean; error?: string }) => {
    if (!r.ok && r.error) onNotice(r.error);
  };
  const shown = new Set(track.automation.lanes.filter((l) => l.shown).map((l) => l.key));
  const automated = new Set(track.automation.lanes.filter((l) => l.points.length > 0).map((l) => l.key));
  const all = automatableOf(track, busNames);
  const nextLane = all.find((a) => !shown.has(a.key) && automated.has(a.key)) ?? all.find((a) => !shown.has(a.key));

  const items: MenuItem[] = all.map((a) => ({
    label: automated.has(a.key) ? `${a.label} •` : a.label,
    checked: a.key === lane.key,
    disabled: shown.has(a.key) && a.key !== lane.key,
    onSelect: () => {
      if (a.key !== lane.key) send({ type: "automation.show", trackId: track.id, key: a.key, on: true, replace: lane.key }).then(report);
    },
  }));
  // Third-party plugins offer the control last moved in their own window: say so until one is.
  const untouched = track.plugins.filter((p) => p.laneParams && !p.laneParams.some((param) => param.touched));
  if (untouched.length)
    items.push(
      { separator: true },
      ...untouched.map((p) => ({ label: t("{name} · move a control in its window to automate it", { name: p.name }), disabled: true, onSelect: () => {} })),
    );

  return (
    <div className="automation-header" style={{ "--track-colour": track.colour } as React.CSSProperties}>
      <div className="automation-header-top">
        <Menu
          label={t("Choose what this lane of {track} controls", { track: track.name })}
          buttonClassName="automation-param"
          buttonContent={
            <>
              <span className="automation-param-name">{laneName(lane.name)}</span>
              <svg viewBox="0 0 10 10" aria-hidden="true">
                <path d="M2.5 4l2.5 2.5L7.5 4" />
              </svg>
            </>
          }
          items={items}
        />
        <span className="automation-value" title={t("Value at the playhead")}>
          {formatValue(lane, now ?? lane.value)}
        </span>
        <button
          type="button"
          className="automation-icon"
          aria-label={t("Close the {name} lane of {track}", { name: laneName(lane.name), track: track.name })}
          title={t("Close lane (the automation stays)")}
          onClick={() => send({ type: "automation.show", trackId: track.id, key: lane.key, on: false }).then(report)}
        >
          <svg viewBox="0 0 12 12" aria-hidden="true">
            <path d="M3 3l6 6M9 3l-6 6" />
          </svg>
        </button>
      </div>
      <div className="automation-header-bottom">
        {first && drawnOnly(track) ? (
          <span className="automation-owner">{track.id === "master" ? t("Master") : t("Folder")}</span>
        ) : first ? (
          <label className="automation-mode" data-mode={track.automation.mode} title={t(MODES.find((m) => m.mode === track.automation.mode)!.hint)}>
            <span className="sr-only">{t("Automation mode for {name}", { name: track.name })}</span>
            <select
              value={track.automation.mode}
              onChange={(e) => send({ type: "automation.setMode", trackId: track.id, mode: e.target.value as AutomationMode }).then(report)}
            >
              {MODES.map((m) => (
                <option key={m.mode} value={m.mode}>
                  {t(m.label)}
                </option>
              ))}
            </select>
          </label>
        ) : (
          <span />
        )}
        <button
          type="button"
          className="automation-icon"
          aria-label={t("Clear the {name} automation of {track}", { name: laneName(lane.name), track: track.name })}
          title={t("Clear this lane's points")}
          disabled={lane.points.length === 0}
          onClick={() => send({ type: "automation.setPoints", key: lane.key, points: [], action: "Clear Automation" }).then(report)}
        >
          <svg viewBox="0 0 12 12" aria-hidden="true">
            <path d="M2.5 3.5h7M5 3.5V2.5h2v1M3.5 3.5l.5 6h4l.5-6" />
          </svg>
        </button>
        <button
          type="button"
          className="automation-icon"
          aria-label={t("Add another automation lane to {track}", { track: track.name })}
          title={nextLane ? t("Add a lane ({name})", { name: nextLane.label }) : t("Every parameter has a lane")}
          disabled={!nextLane}
          onClick={() => nextLane && send({ type: "automation.show", trackId: track.id, key: nextLane.key, on: true }).then(report)}
        >
          <svg viewBox="0 0 12 12" aria-hidden="true">
            <path d="M6 2.5v7M2.5 6h7" />
          </svg>
        </button>
      </div>
    </div>
  );
}

/** Opens the lanes that have curves (else Volume), or closes them all: on a track header and on
    the mixer's master strip. */
export function AutomationToggle({ track, onNotice }: { track: AutomationOwner; onNotice: (message: string) => void }) {
  const lanes = track.automation.lanes;
  const open = lanes.filter((l) => l.shown);
  const curves = lanes.filter((l) => l.points.length > 0);
  const report = (r: { ok: boolean; error?: string }) => {
    if (!r.ok && r.error) onNotice(r.error);
  };

  const toggle = async () => {
    if (open.length) {
      for (const l of open) report(await send({ type: "automation.show", trackId: track.id, key: l.key, on: false }));
      return;
    }
    const keys = curves.length ? curves.map((l) => l.key) : [track.automation.volume];
    for (const key of keys) report(await send({ type: "automation.show", trackId: track.id, key, on: true }));
  };

  return (
    <button
      type="button"
      className="toggle toggle-automation"
      aria-pressed={open.length > 0}
      data-has-curves={open.length === 0 && curves.length > 0}
      aria-label={open.length ? t("Hide automation of {track}", { track: track.name }) : t("Show automation of {track}", { track: track.name })}
      title={open.length ? t("Hide automation (A)") : curves.length ? t("Show automation (A): it has some") : t("Show automation (A)")}
      onClick={toggle}
    >
      <svg viewBox="0 0 12 12" aria-hidden="true">
        <path d="M1.5 9C4 9 4 3 6 3s2 4 4.5 4" />
      </svg>
    </button>
  );
}
