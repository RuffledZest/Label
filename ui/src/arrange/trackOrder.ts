// Track order and colour (arranging step 4): where a dragged track header lands, Alt+Up/Down's
// neighbour, and the colours a track can take. The engine keeps the same colour list
// (engine/daw/TrackOrder.cpp, checked by tests/ui/trackOrder.test.ts).

/** The track colours, in the order new tracks take them. */
export const TRACK_COLOURS: readonly { colour: string; name: string }[] = [
  { colour: "#5b8def", name: "Blue" },
  { colour: "#3ccf7a", name: "Green" },
  { colour: "#e8b931", name: "Yellow" },
  { colour: "#ef6b5b", name: "Red" },
  { colour: "#b07cf0", name: "Purple" },
  { colour: "#3fc6d6", name: "Teal" },
  { colour: "#f08cc0", name: "Pink" },
  { colour: "#a3c95b", name: "Lime" },
];

/** A track as the order logic sees it: folders (arranging step 4b) hold tracks one level deep. */
export type Placed = { id: string; kind: string; parent?: string | null; collapsed?: boolean };

/** A move: in front of `before` (into its folder, if it's in one), or with before "": to the end
    of `into` (a folder) or of the song. What track.move takes. */
export type Move = { before: string; into?: string };

/** The tracks the arrange view shows: a collapsed folder's tracks are hidden. */
export function visibleTracks<T extends Placed>(all: T[]): T[] {
  const collapsed = new Set(all.filter((t) => t.kind === "folder" && t.collapsed).map((t) => t.id));
  return all.filter((t) => !t.parent || !collapsed.has(t.parent));
}

/** Folders and buses stay at the top level. */
const topLevelOnly = (t: Placed) => t.kind === "folder" || t.kind === "bus";

/** The whole list after a move (a folder takes its tracks along), or the same list if the engine
    would refuse it. Used to tell a move that changes nothing, and by the tests. */
export function applyMove<T extends Placed>(all: T[], id: string, move: Move): T[] {
  const me = all.find((t) => t.id === id);
  if (!me) return all;
  const block = [me, ...(me.kind === "folder" ? all.filter((t) => t.parent === id) : [])];
  const rest = all.filter((t) => !block.includes(t));
  const anchor = move.before ? rest.find((t) => t.id === move.before) : undefined;
  if (move.before && !anchor) return all;
  const parent = anchor ? anchor.parent ?? null : move.into ?? null;
  if (parent && (topLevelOnly(me) || !rest.some((t) => t.id === parent && t.kind === "folder"))) return all;
  let at: number;
  if (anchor) at = rest.indexOf(anchor);
  else if (parent) {
    const inside = rest.map((t, i) => (t.parent === parent ? i : -1)).filter((i) => i >= 0);
    at = (inside.length ? inside[inside.length - 1] : rest.findIndex((t) => t.id === parent)) + 1;
  } else at = rest.length;
  const placed = { ...me, parent } as T;
  return [...rest.slice(0, at), placed, ...block.slice(1), ...rest.slice(at)];
}

const sameLayout = (a: Placed[], b: Placed[]) =>
  a.length === b.length && a.every((t, i) => t.id === b[i].id && (t.parent ?? null) === (b[i].parent ?? null));

/** True when the move leaves everything where it is (or would be refused). */
export function stays(all: Placed[], id: string, move: Move): boolean {
  return sameLayout(applyMove(all, id, move), all);
}

/** A track's rows on screen (its header and any open automation lanes), top to bottom. */
export type TrackRows = Placed & { top: number; bottom: number };

/** Where a track dragged to height y would go, with the insertion line at lineY; null when it
    would stay where it is. Rows are the visible tracks. A track goes in front of the row whose
    middle is below the pointer (into that row's folder, if it's in one); over the lower half of an
    open folder's header, to the top of that folder. Folders and buses only land between top-level
    tracks. `all` is every track (collapsed folders' too). */
export function dropTarget(rows: TrackRows[], y: number, dragged: string, all: Placed[] = rows): (Move & { lineY: number }) | null {
  const me = all.find((t) => t.id === dragged);
  if (!me || rows.length === 0) return null;
  const candidates = topLevelOnly(me) ? rows.filter((r) => !r.parent) : rows;
  const at = candidates.findIndex((r) => y < (r.top + r.bottom) / 2);
  let move: Move;
  let lineY: number;
  if (at < 0) {
    // Below the last row's middle. Still over that row: if it's in a folder, or is an open
    // (empty) folder, the track goes in last; past every row, to the end of the song.
    const last = candidates[candidates.length - 1];
    lineY = rows[rows.length - 1].bottom;
    if (!topLevelOnly(me) && y < last.bottom && last.parent) move = { before: "", into: last.parent };
    else if (!topLevelOnly(me) && y < last.bottom && last.kind === "folder" && !last.collapsed) move = { before: "", into: last.id };
    else move = { before: "" };
  } else {
    move = { before: candidates[at].id };
    lineY = candidates[at].top;
    const above = at > 0 ? candidates[at - 1] : undefined;
    // Just below an open folder's header (its lower half): into the folder, at its top.
    if (!topLevelOnly(me) && above && above.kind === "folder" && !above.collapsed && y >= (above.top + above.bottom) / 2) {
      const first = all.find((t) => t.parent === above.id);
      move = first ? { before: first.id } : { before: "", into: above.id };
      lineY = above.bottom;
    }
  }
  return stays(all, dragged, move) ? null : { ...move, lineY };
}

/** Alt+Up (-1) or Alt+Down (+1), one place in the visible order: a track steps into a folder
    it passes (an open one; a collapsed folder is stepped over) and out of the folder at its ends.
    Folders and buses step over whole top-level items. null at the edge. */
export function neighbourMove(all: Placed[], id: string, direction: -1 | 1): Move | null {
  const me = all.find((t) => t.id === id);
  if (!me) return null;
  if (topLevelOnly(me)) {
    const tops = all.filter((t) => !t.parent);
    const i = tops.indexOf(me);
    if (direction < 0) return i > 0 ? { before: tops[i - 1].id } : null;
    return i < tops.length - 1 ? { before: tops[i + 2]?.id ?? "" } : null;
  }
  const shown = visibleTracks(all);
  const i = shown.indexOf(me);
  const parent = me.parent ?? null;
  if (i < 0) return null;
  if (direction < 0) {
    if (i === 0) return null;
    const prev = shown[i - 1];
    if (parent && prev.id === parent) return { before: parent }; // out, above the folder
    if (!parent && prev.parent) return { before: "", into: prev.parent }; // into the folder above, last
    if (!parent && prev.kind === "folder" && !prev.collapsed) return { before: "", into: prev.id }; // an empty open folder
    return { before: prev.id };
  }
  if (i === shown.length - 1) return parent ? { before: "" } : null; // the last folder's last track: out
  const next = shown[i + 1];
  if (parent && next.parent !== parent) return { before: next.id }; // out, below the folder
  if (!parent && next.kind === "folder" && !next.collapsed) {
    const first = all.find((t) => t.parent === next.id);
    return first ? { before: first.id } : { before: "", into: next.id }; // into it, first
  }
  const after = shown[i + 2];
  if (after && (after.parent ?? null) === parent) return { before: after.id };
  return parent ? { before: "", into: parent } : { before: "" };
}
