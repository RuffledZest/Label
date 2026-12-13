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

/** A track's rows on screen (its header and any open automation lanes), top to bottom. */
export type TrackRows = { id: string; top: number; bottom: number };

/** Where a track dragged to height y would go: in front of `before` ("" = the end), with the
    insertion line at lineY. null when it would stay where it is. */
export function dropTarget(rows: TrackRows[], y: number, dragged: string): { before: string; lineY: number } | null {
  if (rows.length === 0) return null;
  const at = rows.findIndex((r) => y < (r.top + r.bottom) / 2);
  const before = at < 0 ? "" : rows[at].id;
  const lineY = at < 0 ? rows[rows.length - 1].bottom : rows[at].top;
  return stays(rows.map((r) => r.id), dragged, before) ? null : { before, lineY };
}

/** Alt+Up (-1) or Alt+Down (+1): the track to move in front of ("" = the end), or null at the edge. */
export function neighbourMove(ids: string[], id: string, direction: -1 | 1): string | null {
  const i = ids.indexOf(id);
  if (i < 0) return null;
  if (direction < 0) return i > 0 ? ids[i - 1] : null;
  if (i >= ids.length - 1) return null;
  return ids[i + 2] ?? "";
}

/** True when moving `id` in front of `before` ("" = the end) leaves the order as it is. */
export function stays(ids: string[], id: string, before: string): boolean {
  const i = ids.indexOf(id);
  if (before === id) return true;
  if (before === "") return i === ids.length - 1;
  return ids.indexOf(before) === i + 1;
}

/** The order after the move, for showing it before the engine answers (and for tests). */
export function moved(ids: string[], id: string, before: string): string[] {
  const rest = ids.filter((x) => x !== id);
  const at = before === "" ? rest.length : rest.indexOf(before);
  return at < 0 ? ids : [...rest.slice(0, at), id, ...rest.slice(at)];
}
