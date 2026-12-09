import { useEffect, useId, useLayoutEffect, useMemo, useRef, useState } from "react";
import { createPortal } from "react-dom";
import { send } from "../bridge/client";
import { rankSounds } from "./sounds";

/** Each voice's sounds, fetched once (a voicebank can have thousands). Keyed by the voice's folder. */
const cache = new Map<string, Promise<string[]>>();

function soundsOf(trackId: string, voicePath: string): Promise<string[]> {
  let list = cache.get(voicePath);
  if (!list) {
    list = send({ type: "vocal.sounds", trackId }).then((reply) => (reply.ok ? reply.sounds : []));
    cache.set(voicePath, list);
    // A failed or empty answer isn't kept: the next open asks again.
    list.then((sounds) => sounds.length === 0 && cache.delete(voicePath));
  }
  return list;
}

/** Under the sound's block, or above it near the bottom of the window; growing from the block. */
function placeBeside(anchor: HTMLElement): React.CSSProperties {
  const r = anchor.getBoundingClientRect();
  const below = window.innerHeight - r.bottom - 12;
  const up = below < 260 && r.top > below;
  return {
    top: up ? "auto" : r.bottom + 4,
    bottom: up ? window.innerHeight - r.top + 4 : "auto",
    left: Math.max(8, Math.min(r.left, window.innerWidth - 248)),
    transformOrigin: up ? "bottom left" : "top left",
  };
}

/**
 * Picks the sound one note sings, from every sound its voice has: a search field over a list,
 * the sounds closest to the note first. Floats over the window beside the sound it was opened
 * from (a portal, like the app's menus). ↑↓ move, Enter picks, Escape closes.
 */
export function SoundPicker({ trackId, voicePath, anchor, current, lyric, edited, onPick, onClose }: {
  trackId: string;
  voicePath: string;
  /** The sound's block, which the list opens under. */
  anchor: HTMLElement;
  /** What the note sings now. */
  current: string;
  lyric: string;
  /** True if a sound was picked by hand (the list then offers Automatic). */
  edited: boolean;
  /** A sound, or "" for the voice's own choice. */
  onPick: (sound: string) => void;
  onClose: () => void;
}) {
  const [all, setAll] = useState<string[] | null>(null);
  const [query, setQuery] = useState("");
  const [active, setActive] = useState(0);
  // Placed before it first shows (a hidden field couldn't take the focus).
  const [style, setStyle] = useState<React.CSSProperties>(() => placeBeside(anchor));
  const panel = useRef<HTMLDivElement>(null);
  const search = useRef<HTMLInputElement>(null);
  const listRef = useRef<HTMLDivElement>(null);
  const id = useId();

  useEffect(() => {
    let live = true;
    soundsOf(trackId, voicePath).then((sounds) => live && setAll(sounds));
    return () => {
      live = false;
    };
  }, [trackId, voicePath]);

  const entries = useMemo(() => {
    const ranked = all ? rankSounds(all, query, current, lyric) : [];
    return edited && !query.trim() ? ["", ...ranked] : ranked;
  }, [all, query, current, lyric, edited]);

  useEffect(() => setActive(0), [query]);

  useLayoutEffect(() => setStyle(placeBeside(anchor)), [anchor]);
  useEffect(() => search.current?.focus(), []);

  // Closes on a press outside it, or when the window resizes.
  useEffect(() => {
    const outside = (e: PointerEvent) => !panel.current?.contains(e.target as Node) && onClose();
    window.addEventListener("pointerdown", outside, true);
    window.addEventListener("resize", onClose);
    return () => {
      window.removeEventListener("pointerdown", outside, true);
      window.removeEventListener("resize", onClose);
    };
  }, [onClose]);

  useEffect(() => {
    listRef.current?.querySelector(`[data-index="${active}"]`)?.scrollIntoView({ block: "nearest" });
  }, [active]);

  const onKeyDown = (e: React.KeyboardEvent) => {
    e.stopPropagation(); // the piano roll's shortcuts stay quiet while typing here
    if (e.key === "ArrowDown") (e.preventDefault(), setActive((a) => Math.min(entries.length - 1, a + 1)));
    else if (e.key === "ArrowUp") (e.preventDefault(), setActive((a) => Math.max(0, a - 1)));
    else if (e.key === "Enter") {
      e.preventDefault();
      if (entries[active] !== undefined) onPick(entries[active]);
    } else if (e.key === "Escape") (e.preventDefault(), onClose());
    else if (e.key === "Tab") onClose();
  };

  const optionId = (i: number) => `${id}-${i}`;

  return createPortal(
    <div ref={panel} className="sound-picker" style={style} onKeyDown={onKeyDown}>
      <input
        ref={search}
        className="sound-picker-search"
        type="text"
        role="combobox"
        aria-expanded="true"
        aria-controls={id}
        aria-activedescendant={entries.length ? optionId(active) : undefined}
        aria-label="Find a sound"
        placeholder={current ? `Sound for “${lyric}”` : "Find a sound"}
        spellCheck={false}
        value={query}
        onChange={(e) => setQuery(e.target.value)}
      />
      <div ref={listRef} id={id} className="sound-picker-list" role="listbox" aria-label="Sounds">
        {all === null && <div className="sound-picker-note">Loading the voice’s sounds…</div>}
        {all !== null && entries.length === 0 && (
          <div className="sound-picker-note">{all.length ? `No sound has “${query.trim()}”` : "This voice lists no sounds."}</div>
        )}
        {entries.map((sound, i) => (
          <div
            key={sound || "(automatic)"}
            id={optionId(i)}
            data-index={i}
            role="option"
            aria-selected={i === active}
            className="sound-picker-option"
            data-current={sound === current && !!sound}
            onPointerMove={() => setActive(i)}
            onPointerDown={(e) => {
              e.preventDefault(); // keep focus in the search field
              onPick(sound);
            }}
          >
            {sound === "" ? <span className="sound-picker-auto">Automatic</span> : sound}
            {sound === current && sound !== "" && <span className="sound-picker-tag">now</span>}
          </div>
        ))}
      </div>
    </div>,
    document.body,
  );
}
