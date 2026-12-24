import type { BrowserFile, BrowserFolder, BrowserPlace, KnownPlugin, EffectType, InstrumentPreset } from "../bridge/protocol";

/** What the browser hands over when something in it is dragged onto the song or added. */
export type BrowserItem =
  | { type: "file"; kind: BrowserFile["kind"]; path: string; name: string }
  | { type: "instrument"; name: string; preset?: string; plugin?: string }
  | { type: "effect"; name: string; effect?: string; plugin?: string };

/** The drag's own data type, so the timeline knows a browser drag from files out of Explorer. */
export const BROWSER_DRAG = "application/x-label-browser-item";

// A page may not read a drag's data until it is dropped, and the timeline has to know what is over
// it (an effect needs a track, a file a time): the item being dragged is kept here meanwhile.
let dragged: BrowserItem | null = null;
export const setDragged = (item: BrowserItem | null) => void (dragged = item);
export const draggedItem = () => dragged;

/** A row of the panel's list. */
export type Row =
  | { row: "place"; place: BrowserPlace }
  | { row: "folder"; folder: BrowserFolder }
  /** detail: beside its name. An audio file's length goes there once it is known (its size, when it can't be). */
  | { row: "item"; item: BrowserItem; detail: string }
  | { row: "heading"; text: string };

/** What a row is, wherever it is in the list: a folder read again keeps the same one chosen. */
export function rowKey(row: Row): string | null {
  if (row.row === "heading") return null;
  if (row.row !== "item") return row.row === "place" ? row.place.path : row.folder.path;
  const { item } = row;
  return item.type === "file" ? item.path : `${item.type}:${item.plugin ?? (item.type === "instrument" ? item.preset : item.effect)}`;
}

/** The folder a folder is in; null at the top of a drive, a network share or the file system. */
export function parentOf(path: string): string | null {
  const windows = /^([A-Za-z]:\\|\\\\[^\\]+\\[^\\]+)/.exec(path)?.[1];
  const root = windows ?? "/";
  const trimmed = path.length > root.length ? path.replace(/[\\/]+$/, "") : path;
  if (trimmed.length <= root.length) return null;
  const cut = trimmed.slice(0, trimmed.lastIndexOf(windows ? "\\" : "/"));
  return cut.length < root.length ? root : cut;
}

export const isChoosable = (row: Row) => row.row !== "heading";

/** Whether every word of the search is in `text`, in any order and case. */
export function matches(text: string, search: string): boolean {
  const lower = text.toLocaleLowerCase();
  return search.toLocaleLowerCase().split(/\s+/).every((word) => lower.includes(word));
}

/** A file's size as Explorer would say it: "812 KB", "4.2 MB". */
export function formatSize(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${Math.round(bytes / 1024)} KB`;
  const mb = bytes / (1024 * 1024);
  return mb < 1024 ? `${mb < 10 ? mb.toFixed(1) : Math.round(mb)} MB` : `${(mb / 1024).toFixed(1)} GB`;
}

/** How long a sound is: "0.35 s", "4.2 s", "1:24", "1:02:30". */
export function formatLength(seconds: number): string {
  if (seconds < 0.995) return `${Math.max(0.01, seconds).toFixed(2)} s`;
  if (seconds < 59.95) return `${seconds.toFixed(1)} s`;
  const whole = Math.round(seconds), two = (n: number) => String(n).padStart(2, "0");
  const minutes = Math.floor(whole / 60);
  return minutes < 60 ? `${minutes}:${two(whole % 60)}` : `${Math.floor(minutes / 60)}:${two(minutes % 60)}:${two(whole % 60)}`;
}

/** An open folder's rows: its folders, then its files. */
export function fileRows(folders: BrowserFolder[], files: BrowserFile[], search: string): Row[] {
  return [
    ...folders.filter((f) => matches(f.name, search)).map((folder): Row => ({ row: "folder", folder })),
    ...files
      .filter((f) => matches(f.name, search))
      .map((f): Row => ({ row: "item", item: { type: "file", kind: f.kind, path: f.path, name: f.name }, detail: f.kind === "song" ? "Song" : formatSize(f.bytes) })),
  ];
}

/** Label's own sounds or effects first, then the plugins, each under its maker. */
function withPlugins(own: Row[], plugins: KnownPlugin[], search: string, item: (p: KnownPlugin) => BrowserItem): Row[] {
  const rows: Row[] = own.length ? [{ row: "heading", text: "Label" }, ...own] : [];
  const makers = new Map<string, KnownPlugin[]>();
  for (const p of plugins)
    if (matches(`${p.name} ${p.vendor}`, search)) makers.set(p.vendor || "Other", [...(makers.get(p.vendor || "Other") ?? []), p]);
  for (const maker of [...makers.keys()].sort((a, b) => a.localeCompare(b)))
    rows.push(
      { row: "heading", text: maker },
      ...makers.get(maker)!.sort((a, b) => a.name.localeCompare(b.name)).map((p): Row => ({ row: "item", item: item(p), detail: p.format })),
    );
  return rows;
}

export function instrumentRows(presets: InstrumentPreset[], plugins: KnownPlugin[], search: string): Row[] {
  // Label's first few, then its library by group ("bells" finds the group's too).
  const own: Row[] = [];
  let group = "";
  for (const p of presets.filter((p) => matches(`${p.name} ${p.group}`, search))) {
    if (p.group !== group) own.push({ row: "heading", text: p.group });
    group = p.group;
    own.push({ row: "item", item: { type: "instrument", name: p.name, preset: p.id }, detail: "" });
  }
  return withPlugins(own, plugins, search, (p) => ({ type: "instrument", name: p.name, plugin: p.id }));
}

export function effectRows(effects: EffectType[], plugins: KnownPlugin[], search: string): Row[] {
  const own = effects.filter((e) => matches(e.name, search)).map((e): Row => ({ row: "item", item: { type: "effect", name: e.name, effect: e.id }, detail: "" }));
  return withPlugins(own, plugins, search, (p) => ({ type: "effect", name: p.name, plugin: p.id }));
}

/** The row a key moves to from `at` (-1: none yet): headings are passed over; null when it can't move. */
export function nextRow(rows: Row[], at: number, key: "up" | "down" | "first" | "last"): number | null {
  const step = key === "up" || key === "last" ? -1 : 1;
  let i = key === "first" ? 0 : key === "last" ? rows.length - 1 : at < 0 ? (step > 0 ? 0 : rows.length - 1) : at + step;
  while (i >= 0 && i < rows.length && !isChoosable(rows[i])) i += step;
  return i >= 0 && i < rows.length ? i : null;
}
