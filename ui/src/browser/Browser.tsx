import { useCallback, useEffect, useId, useLayoutEffect, useMemo, useRef, useState } from "react";
import { on, send } from "../bridge/client";
import { HelpButton } from "../help/HelpButton";
import { t } from "../i18n/i18n";
import type { BrowserListing, BrowserPlace, BrowserState, BrowserTab, EffectType, InstrumentPreset, KnownPlugin } from "../bridge/protocol";
import { BROWSER_DRAG, effectRows, fileRows, formatLength, instrumentRows, matches, nextRow, parentOf, rowKey, setDragged, type BrowserItem, type Row } from "./items";
import { useLengths } from "./useLengths";
import "./browser.css";

const ROW_HEIGHT = 26;
const TABS: { id: BrowserTab; label: string }[] = [
  { id: "files", label: "Files" },
  { id: "instruments", label: "Instruments" },
  { id: "effects", label: "Effects" },
];

type Props = {
  places: BrowserPlace[];
  onPlaces: (places: BrowserPlace[]) => void;
  /** Where the panel was left (tab, folder), kept with the app's settings. */
  state: BrowserState;
  onState: (change: Partial<BrowserState>) => void;
  presets: InstrumentPreset[];
  effects: EffectType[];
  plugins: KnownPlugin[];
  /** Adds an item to the song (Enter, a double-click): a file at the playhead, an effect on the current track. */
  onAdd: (item: BrowserItem) => void;
  /** The current track, if it is an instrument track: the one whose sound can be changed. */
  soundTrack: { name: string } | null;
  onSetSound: (item: BrowserItem) => void;
  onClose: () => void;
  onNotice: (message: string) => void;
};

/**
 * The browser: files, instruments and effects in a panel on the left, to listen to and drag onto
 * the song. A list box with one tab stop: arrows move, → opens a folder, ← goes up, Enter adds.
 */
export function Browser({ places, onPlaces, state, onState, presets, effects, plugins, onAdd, soundTrack, onSetSound, onClose, onNotice }: Props) {
  const { tab, path, autoPreview } = state;
  const [listing, setListing] = useState<BrowserListing | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [search, setSearch] = useState("");
  /** The chosen row, by what it is (rowKey): its place in the list can change when it is read again. */
  const [chosenKey, setChosenKey] = useState<string | null>(null);
  const [playing, setPlaying] = useState<string | null>(null);
  const list = useRef<HTMLDivElement>(null);
  const id = useId();

  // ---- The open folder ---------------------------------------------------------------------------
  const wanted = useRef<string | null>(null);
  const load = useCallback(async (folder: string) => {
    wanted.current = folder;
    const reply = await send({ type: "browser.list", path: folder });
    if (wanted.current !== folder || (!reply.ok && reply.code === "stale")) return; // another was asked for meanwhile
    if (reply.ok) setListing(reply);
    setError(reply.ok ? null : reply.error);
  }, []);

  useEffect(() => {
    setListing(null);
    setError(null);
    wanted.current = null;
    if (path) void load(path);
  }, [path, load]);

  // Files change outside Label: read the folder again when its window comes back to the front.
  useEffect(() => {
    if (!path) return;
    const again = () => void load(path);
    window.addEventListener("focus", again);
    return () => window.removeEventListener("focus", again);
  }, [path, load]);

  const rows = useMemo((): Row[] => {
    if (tab === "instruments") return instrumentRows(presets, plugins.filter((p) => p.instrument), search);
    if (tab === "effects") return effectRows(effects, plugins.filter((p) => !p.instrument), search);
    if (!path) return places.filter((p) => matches(p.name, search)).map((place) => ({ row: "place", place }));
    return listing ? fileRows(listing.folders, listing.files, search) : [];
  }, [tab, path, places, listing, search, presets, effects, plugins]);

  const at = chosenKey === null ? -1 : rows.findIndex((r) => rowKey(r) === chosenKey);

  // ---- Listening ---------------------------------------------------------------------------------
  useEffect(() => on("browser.previewEnded", ({ path }) => setPlaying((p) => (p === path ? null : p))), []);
  const silence = useCallback(() => {
    setPlaying(null);
    void send({ type: "browser.stopPreview" });
  }, []);
  const latest = useRef(0);
  const listen = async (item: BrowserItem) => {
    if (item.type !== "file" || item.kind !== "audio") return silence();
    const mine = ++latest.current;
    setPlaying(item.path);
    const reply = await send({ type: "browser.preview", path: item.path });
    if (mine !== latest.current || reply.ok) return;
    setPlaying(null);
    onNotice(reply.error);
  };
  useEffect(() => () => silence(), [silence]); // closing the panel stops it

  // ---- Moving about ------------------------------------------------------------------------------
  const go = (to: { tab?: BrowserTab; path?: string | null }) => {
    if (playing) silence();
    setSearch("");
    setChosenKey(null);
    if (list.current) list.current.scrollTop = 0;
    onState(to);
  };
  const up = () => path && go({ path: places.some((p) => p.path === path) ? null : parentOf(path) });

  const choose = (i: number) => {
    const row = rows[i];
    setChosenKey(rowKey(row));
    if (row?.row === "item" && row.item.type === "file" && autoPreview) void listen(row.item);
    // Keep it in view: the list draws only the rows on screen, so there may be no element to scroll to.
    const box = list.current;
    if (!box) return;
    if (i * ROW_HEIGHT < box.scrollTop) box.scrollTop = i * ROW_HEIGHT;
    else if ((i + 1) * ROW_HEIGHT > box.scrollTop + box.clientHeight) box.scrollTop = (i + 1) * ROW_HEIGHT - box.clientHeight;
  };
  const open = (row: Row | undefined) => {
    if (row?.row === "place") go({ path: row.place.path });
    else if (row?.row === "folder") go({ path: row.folder.path });
    else if (row?.row === "item") onAdd(row.item);
  };

  const onKeyDown = (e: React.KeyboardEvent) => {
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    const moves: Record<string, "up" | "down" | "first" | "last"> = { ArrowUp: "up", ArrowDown: "down", Home: "first", End: "last" };
    const row = rows[at];
    if (moves[e.key]) {
      const next = nextRow(rows, at, moves[e.key]);
      if (next !== null) choose(next);
    } else if (e.key === "Enter") {
      if (!e.repeat) open(row); // held down, it would add copy after copy
    }
    else if (e.key === "ArrowRight") {
      if (row?.row === "place" || row?.row === "folder") open(row);
    } else if (e.key === "ArrowLeft" || e.key === "Backspace") {
      if (tab === "files") up();
    } else if (e.key === "Delete") {
      if (row?.row === "place" && row.place.added) void removeFolder(row.place);
    } else return;
    // The song's own keys for these (nudge, go to start, delete clips) stay out of it.
    e.preventDefault();
    e.stopPropagation();
  };

  const addFolder = async () => {
    const reply = await send({ type: "browser.addFolder" });
    if (!reply.ok) return onNotice(reply.error);
    if (reply.places) onPlaces(reply.places);
  };
  const removeFolder = async (place: BrowserPlace) => {
    const reply = await send({ type: "browser.removeFolder", path: place.path });
    if (reply.ok) onPlaces(reply.places);
    else onNotice(reply.error);
  };

  const chosen = rows[at];
  const folderName = path && (path.split(/[\\/]/).filter(Boolean).at(-1) ?? path);
  const chosenItem = chosen?.row === "item" ? chosen.item : null;
  const chosenFile = chosen?.row === "item" && chosen.item.type === "file" ? chosen.item : null;
  const empty = emptyMessage({ tab, path, search, loading: tab === "files" && !!path && !listing && !error, error });

  return (
    // Space and Enter on a button here press it (elsewhere they play and go to the start).
    <aside className="browser" aria-label={t("Browser")}
      onKeyDown={(e) => {
        if ((e.key === " " || e.key === "Enter") && (e.target as HTMLElement).closest("button")) e.stopPropagation();
      }}>
      <div className="browser-tabs" role="tablist" aria-label={t("What to browse")}
        onKeyDown={(e) => {
          if (e.key !== "ArrowLeft" && e.key !== "ArrowRight") return;
          e.preventDefault();
          e.stopPropagation();
          const next = TABS[(TABS.findIndex((t) => t.id === tab) + (e.key === "ArrowRight" ? 1 : TABS.length - 1)) % TABS.length];
          go({ tab: next.id });
          document.getElementById(`${id}-${next.id}`)?.focus();
        }}>
        {TABS.map((x) => (
          <button key={x.id} id={`${id}-${x.id}`} type="button" role="tab" aria-selected={tab === x.id} tabIndex={tab === x.id ? 0 : -1} aria-controls={`${id}-list`} onClick={() => tab !== x.id && go({ tab: x.id })}>
            {t(x.label)}
          </button>
        ))}
        <button type="button" className="icon-button browser-close" aria-label={t("Close the browser")} title={t("Close the browser")} onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M4 4l8 8M12 4l-8 8" /></svg>
        </button>
      </div>

      <div className="browser-head">
        {tab === "files" && path && (
          <button type="button" className="icon-button" aria-label={t("Up one folder")} title={t("Up one folder (←)")} onClick={up}>
            <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M10 3L5 8l5 5" /></svg>
          </button>
        )}
        <input type="search" className="browser-search" value={search} placeholder={searchHint(tab, folderName)} aria-label={searchHint(tab, folderName)}
          onChange={(e) => {
            setSearch(e.target.value);
            setChosenKey(null);
          }}
          onKeyDown={(e) => {
            if (e.nativeEvent.isComposing) return;
            if (e.key === "ArrowDown") {
              e.preventDefault();
              const first = nextRow(rows, -1, "down");
              list.current?.focus();
              if (first !== null) choose(first);
            } else if (e.key === "Escape" && search) {
              e.stopPropagation();
              setSearch("");
            }
          }} />
        <HelpButton topic="browser" />
      </div>

      <RowList ref={list} id={`${id}-list`} rows={rows} at={at} label={t(TABS.find((x) => x.id === tab)!.label)} playing={playing}
        onKeyDown={onKeyDown} onChoose={choose} onOpen={open} onRemovePlace={removeFolder}
        onDrag={(item) => {
          if (playing) silence();
          setDragged(item);
        }}
        empty={empty} />
      {listing?.truncated && tab === "files" && <p className="browser-note">{t("This folder has more files than fit here: only the first 5,000 were read.")}</p>}

      {tab === "instruments" && (
        <div className="browser-foot">
          <button type="button" className="text-button" disabled={chosenItem?.type !== "instrument"} onClick={() => chosenItem && onAdd(chosenItem)}>{t("New Track")}</button>
          <button type="button" className="text-button browser-use" disabled={!soundTrack || chosenItem?.type !== "instrument"} onClick={() => chosenItem && onSetSound(chosenItem)}
            title={soundTrack ? t("Its clips and effects stay") : t("Select an instrument track to change its sound")}>
            {soundTrack ? t("Use on {track}", { track: soundTrack.name }) : t("Use on Track")}
          </button>
        </div>
      )}
      {tab === "files" && (
        <div className="browser-foot">
          {!path ? (
            <button type="button" className="text-button" onClick={addFolder}>{t("Add Folder…")}</button>
          ) : (
            <>
              <button type="button" className="icon-button" disabled={chosenFile?.kind !== "audio"} aria-pressed={!!playing}
                aria-label={playing ? t("Stop listening") : t("Listen to the chosen file")} title={playing ? t("Stop listening") : t("Listen to the chosen file")}
                onClick={() => (playing ? silence() : chosenFile && listen(chosenFile))}>
                <svg viewBox="0 0 16 16" aria-hidden="true">{playing ? <rect x="4" y="4" width="8" height="8" rx="1" /> : <path d="M5 3l8 5-8 5z" />}</svg>
              </button>
              <label className="browser-auto" title={t("Play each audio file as you choose it")}>
                <input type="checkbox" checked={autoPreview} onChange={(e) => onState({ autoPreview: e.target.checked })} />
                {t("Play when chosen")}
              </label>
            </>
          )}
        </div>
      )}
    </aside>
  );
}

/** The search box says where it looks: in Files, the open folder's name. */
const searchHint = (tab: BrowserTab, folder: string | null) =>
  tab === "instruments" ? t("Search instruments") : tab === "effects" ? t("Search effects") : folder ? t("Search {folder}", { folder }) : t("Search folders");

function emptyMessage({ tab, path, search, loading, error }: { tab: BrowserTab; path: string | null; search: string; loading: boolean; error: string | null }) {
  if (tab === "files" && error) return error;
  if (loading) return t("Reading the folder…");
  if (search) return t("Nothing here matches “{search}”.", { search });
  if (tab === "files" && path) return t("No audio, MIDI, UST, USTX, DAWproject files or songs in this folder.");
  return t("Nothing here yet.");
}

/** The rows, of which only those on screen are drawn (a sample folder can hold thousands). */
function RowList({ ref, id, rows, at, label, playing, empty, onKeyDown, onChoose, onOpen, onRemovePlace, onDrag }: {
  ref: React.RefObject<HTMLDivElement | null>;
  id: string;
  rows: Row[];
  at: number;
  label: string;
  playing: string | null;
  empty: string;
  onKeyDown: (e: React.KeyboardEvent) => void;
  onChoose: (i: number) => void;
  onOpen: (row: Row) => void;
  onRemovePlace: (place: BrowserPlace) => void;
  onDrag: (item: BrowserItem | null) => void;
}) {
  const [view, setView] = useState({ top: 0, height: 600 });
  useLayoutEffect(() => {
    const box = ref.current!;
    const measure = () => setView({ top: box.scrollTop, height: box.clientHeight });
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(box);
    return () => observer.disconnect();
  }, [ref]);

  // The row the first click of a double-click was on. Opening a folder puts other rows under the
  // pointer, and the second click must not add or open what happens to be there.
  const pressed = useRef<string | null>(null);

  const first = Math.max(0, Math.floor(view.top / ROW_HEIGHT) - 8);
  const last = Math.min(rows.length, Math.ceil((view.top + view.height) / ROW_HEIGHT) + 8);

  const lengthOf = useLengths(rows, first, last);

  return (
    <div ref={ref} id={id} className="browser-list" role="listbox" aria-label={label} tabIndex={0} aria-activedescendant={at >= first && at < last ? `${id}-${at}` : undefined}
      onKeyDown={onKeyDown} onScroll={(e) => setView({ top: e.currentTarget.scrollTop, height: e.currentTarget.clientHeight })}>
      {rows.length === 0 && <p className="browser-empty" role="status">{empty}</p>}
      <div className="browser-rows" style={{ height: rows.length * ROW_HEIGHT }}>
        {rows.slice(first, last).map((row, k) => {
          const i = first + k;
          const place = { top: i * ROW_HEIGHT, height: ROW_HEIGHT };
          if (row.row === "heading") return <div key={i} className="browser-heading" role="presentation" style={place}>{t(row.text)}</div>;
          const item = row.row === "item" ? row.item : null;
          const name = row.row === "place" ? row.place.name : row.row === "folder" ? row.folder.name : row.item.name;
          const full = row.row === "place" ? row.place.path : row.row === "folder" ? row.folder.path : item?.type === "file" ? item.path : name;
          const audio = item?.type === "file" && item.kind === "audio";
          const seconds = audio ? lengthOf(item.path) : undefined;
          // Nothing until it is known: a size that turns into a length would only flicker.
          const detail = row.row !== "item" ? "" : !audio ? row.detail : seconds === undefined ? "" : seconds > 0 ? formatLength(seconds) : row.detail;
          return (
            <div key={i} id={`${id}-${i}`} className="browser-row" role="option" aria-selected={i === at} style={place} title={audio && row.row === "item" ? `${full}\n${row.detail}` : full}
              data-kind={item ? (item.type === "file" ? item.kind : item.type) : "folder"} data-playing={item?.type === "file" && item.path === playing}
              draggable={!!item}
              onDragStart={(e) => {
                if (!item) return;
                e.dataTransfer.setData(BROWSER_DRAG, JSON.stringify(item));
                e.dataTransfer.effectAllowed = "copy";
                onDrag(item);
              }}
              onDragEnd={() => onDrag(null)}
              onClick={(e) => {
                if (e.detail > 1) return;
                pressed.current = rowKey(row);
                if (item) onChoose(i);
                else onOpen(row);
              }}
              onDoubleClick={() => item && pressed.current === rowKey(row) && onOpen(row)}>
              <RowIcon row={row} />
              <span className="browser-name">{name}</span>
              {detail && <span className="browser-detail">{detail}</span>}
              {row.row === "place" && row.place.added && (
                <button type="button" className="browser-remove" tabIndex={-1} aria-label={t("Take {name} off this list (the folder stays)", { name })} title={t("Take off this list (Delete; the folder stays)")}
                  onClick={(e) => {
                    e.stopPropagation();
                    onRemovePlace(row.place);
                  }}>
                  <svg viewBox="0 0 12 12" aria-hidden="true"><path d="M3 3l6 6M9 3l-6 6" /></svg>
                </button>
              )}
            </div>
          );
        })}
      </div>
    </div>
  );
}

function RowIcon({ row }: { row: Row }) {
  const kind = row.row !== "item" ? "folder" : row.item.type === "file" ? row.item.kind : row.item.type;
  return (
    <svg className="browser-icon" viewBox="0 0 16 16" aria-hidden="true">
      {kind === "folder" && <path d="M2 4.5h4l1.5 1.5H14v6.5H2z" />}
      {kind === "audio" && <path d="M3 7v2M5.5 5v6M8 3v10M10.5 5.5v5M13 7v2" />}
      {kind === "score" && <path d="M6 12V3.5l6-1.5v8.5M6 12a1.75 1.5 0 11-3.5 0 1.75 1.5 0 013.5 0zM12 10.5a1.75 1.5 0 11-3.5 0 1.75 1.5 0 013.5 0z" />}
      {kind === "song" && <path d="M2.5 3.5h11v9h-11zM5 6h4M7 8.5h4" />}
      {kind === "instrument" && <path d="M2.5 3.5h11v9h-11zM6 3.5V9M10 3.5V9" />}
      {kind === "effect" && <path d="M2 8h2.5l1.5-4 3 8 1.5-4H14" />}
    </svg>
  );
}
