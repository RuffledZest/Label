import { useEffect, useMemo, useRef, useState } from "react";
import { t } from "../i18n/i18n";
import type { Note, NotePhonemes, SoundEdit } from "../bridge/protocol";
import { SoundPicker, SpellingEditor } from "./SoundPicker";
import { editsOf, isAutomatic, spellingOf, withSoundEdit, withSpelling, wordStart } from "./sounds";

/** One sound on the timeline (seconds), as last rendered. */
type Block = {
  note: number;
  /** Which of the note's sounds (0 = the first; English words sing several). */
  k: number;
  alias: string;
  begin: number;
  /** Where the next sound begins, or the note's end. */
  end: number;
  /** The note's start, where the first sound's vowel lands (its consonant comes before). */
  noteStart: number;
  overlap: number;
  edit: SoundEdit | undefined;
  /** DiffSinger: the note its word starts on. */
  word?: number;
};

type Drag = { block: Block; mode: "lead" | "overlap"; x0: number; dx: number; moved: boolean };

/** Arrow keys move a sound by this much (Shift: more). */
const NUDGE_MS = 5;
const NUDGE_BIG_MS = 25;
/** Pixels a drag must move before it changes anything (a press that barely moves isn't a drag). */
const CLICK_SLOP = 4;

/**
 * The Sounds lane: each sound the notes start, where it starts and how it joins the one before,
 * so a word the voice gets wrong can be fixed by hand. A block runs from where the sound starts
 * to where the next one starts; its shaded start is the consonant before the note, its ramp the
 * crossfade with the sound before.
 *
 * Drag a block's left edge to start its consonant earlier or later (the vowel stays on the
 * note), drag the handle at the ramp's end to change the crossfade, click to pick another sound,
 * double-click to make it automatic again. Keyboard: Enter picks, ←/→ move the start, Ctrl+←/→
 * change the crossfade (Shift: bigger steps), Delete resets.
 */
export function SoundLane({ kind, trackId, clipId, voicePath, notes, phonemes: reported, pxPerBeat, width, scroller, toBeat, toSeconds, onCommit }: {
  /** A DiffSinger voice shows each phoneme, has no crossfades, and spells whole words. */
  kind: "utau" | "diffsinger";
  trackId: string;
  /** The clip being edited (its voice may be its own); none in the plugin. */
  clipId?: string;
  voicePath: string;
  notes: Note[];
  /** Per note, once its phrase has rendered. */
  phonemes: (NotePhonemes | null)[] | undefined;
  pxPerBeat: number;
  width: number;
  scroller: React.RefObject<HTMLDivElement | null>;
  toBeat: (seconds: number) => number;
  toSeconds: (beat: number) => number;
  onCommit: (next: Note[], action: string) => void;
}) {
  // While a phrase renders again (after an edit) its notes have no sounds reported (a clip with one
  // phrase, none at all): the lane keeps showing the ones from before, so it doesn't empty out and
  // a focused sound keeps its focus. Forgotten when notes are added or removed.
  const lastKnown = useRef<(NotePhonemes | null)[]>([]);
  const phonemes = useMemo(() => {
    const before = lastKnown.current.length === notes.length ? lastKnown.current : [];
    const merged = notes.map((_, i) => reported?.[i] ?? before[i] ?? null);
    lastKnown.current = merged;
    return merged.some(Boolean) ? merged : undefined;
  }, [reported, notes]);
  const [scrollLeft, setScrollLeft] = useState(0);
  const [drag, setDrag] = useState<Drag | null>(null);
  // A committed drag stays where it was dropped until the new render reports the sound's place.
  const [pending, setPending] = useState<Drag | null>(null);
  const [picking, setPicking] = useState<{ block: Block; anchor: HTMLElement } | null>(null);
  const blockRefs = useRef(new Map<string, HTMLButtonElement>());
  // A press that dragged an edge or handle isn't also a click.
  const dragged = useRef(false);

  useEffect(() => {
    const el = scroller.current;
    if (!el) return;
    const sync = () => setScrollLeft(el.scrollLeft);
    sync();
    el.addEventListener("scroll", sync, { passive: true });
    return () => el.removeEventListener("scroll", sync);
  }, [scroller]);

  // A dropped sound stays where it was dropped until the render reports it somewhere new (or, if
  // the engine kept it where it was, for a few seconds).
  useEffect(() => {
    if (!pending) return;
    const { note, k, begin } = pending.block;
    const now = reported?.[note]?.sounds?.[k];
    if (!now) return; // still rendering
    const noteStart = notes[note] ? toSeconds(notes[note].start) : NaN;
    if (Math.abs(noteStart - now.lead - begin) > 0.0001 || Math.abs((now.overlap ?? 0) - pending.block.overlap) > 0.0001) setPending(null);
  }, [reported]); // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => {
    if (!pending) return;
    const t = setTimeout(() => setPending(null), 4000);
    return () => clearTimeout(t);
  }, [pending]);

  const blocks = useMemo(() => {
    const list: Block[] = [];
    notes.forEach((n, i) => {
      const p = phonemes?.[i];
      if (!p) return;
      const noteStart = toSeconds(n.start);
      const edits = editsOf(n);
      const sounds = p.sounds ?? [{ alias: p.alias, lead: p.lead, overlap: 0 }];
      sounds.forEach((s, k) =>
        list.push({
          note: i, k, alias: s.alias, begin: noteStart - s.lead, end: toSeconds(n.start + n.length), noteStart, overlap: s.overlap, edit: edits[k],
          word: kind === "diffsinger" ? (s.word ?? wordStart(notes, i)) : undefined,
        }),
      );
    });
    list.sort((a, b) => a.begin - b.begin);
    // Each sound lasts until the next one starts (within its note's phrase).
    list.forEach((b, i) => {
      const next = list[i + 1];
      if (next && next.begin < b.end + 0.02) b.end = Math.max(b.begin + 0.02, next.begin);
    });
    return list;
  }, [notes, phonemes, toSeconds, kind]);
  const crossfades = kind === "utau";

  const xOf = (seconds: number) => toBeat(seconds) * pxPerBeat;
  /** Seconds between two x positions around a time (the song's tempo may change there). */
  const secondsFor = (at: number, dx: number) => toSeconds(toBeat(at) + dx / pxPerBeat) - at;
  const keyOf = (b: Block) => `${b.note}:${b.k}`;

  const commitEdit = (b: Block, patch: Partial<SoundEdit> | null, action: string) =>
    onCommit(notes.map((n, i) => (i === b.note ? withSoundEdit(n, b.k, patch) : n)), action);

  const commitDrag = (d: Drag) => {
    const delta = secondsFor(d.block.begin, d.dx) * 1000;
    if (d.mode === "lead") commitEdit(d.block, { lead: (d.block.edit?.lead ?? 0) - delta }, "Move Sound");
    else commitEdit(d.block, { overlap: (d.block.edit?.overlap ?? 0) + delta }, "Change Crossfade");
  };

  const onPointerDown = (e: React.PointerEvent<HTMLButtonElement>, b: Block) => {
    if (e.button !== 0) return;
    const part = (e.target as HTMLElement).dataset.part;
    const mode = part === "edge" ? "lead" : part === "fade" ? "overlap" : "pick";
    dragged.current = mode !== "pick";
    if (mode === "pick") return; // a click: see onClick
    e.currentTarget.setPointerCapture(e.pointerId);
    setDrag({ block: b, mode, x0: e.clientX, dx: 0, moved: false });
  };

  const onPointerMove = (e: React.PointerEvent) => {
    if (!drag) return;
    const dx = e.clientX - drag.x0;
    setDrag({ ...drag, dx, moved: drag.moved || Math.abs(dx) > CLICK_SLOP });
  };

  const onPointerUp = (e: React.PointerEvent) => {
    // Measured from this event: the last move may not have rendered yet.
    const d = drag && { ...drag, dx: e.clientX - drag.x0, moved: drag.moved || Math.abs(e.clientX - drag.x0) > CLICK_SLOP };
    setDrag(null);
    // A press on an edge that didn't move is a click (on a short phoneme the edge is most of it).
    if (!d?.moved) return void (dragged.current = false);
    setPending(d);
    commitDrag(d);
  };

  /** A click (or Enter/Space on a focused sound) opens the picker; the second click of a
      double-click doesn't (the double-click resets the sound instead). */
  const onClick = (e: React.MouseEvent<HTMLButtonElement>, b: Block) => {
    if (dragged.current) return void (dragged.current = false);
    if (e.detail > 1) return;
    setPicking({ block: b, anchor: e.currentTarget });
  };

  const onKeyDown = (e: React.KeyboardEvent<HTMLButtonElement>, b: Block) => {
    const step = e.shiftKey ? NUDGE_BIG_MS : NUDGE_MS;
    const sign = e.key === "ArrowLeft" ? -1 : e.key === "ArrowRight" ? 1 : 0;
    // Ctrl (⌘ on a Mac) + ←/→: the crossfade. (Not Alt: Alt+← and Alt+→ are a browser's Back and Forward.)
    if (sign && (e.ctrlKey || e.metaKey) && crossfades) commitEdit(b, { overlap: (b.edit?.overlap ?? 0) + sign * step }, "Change Crossfade");
    // ← starts the sound earlier (a longer lead), → later.
    else if (sign) commitEdit(b, { lead: (b.edit?.lead ?? 0) - sign * step }, "Move Sound");
    else if (e.key === "Delete" || e.key === "Backspace") commitEdit(b, null, "Reset Sound");
    else return;
    e.preventDefault();
    e.stopPropagation();
  };

  const closePicker = () => {
    const b = picking?.block;
    setPicking(null);
    if (b) blockRefs.current.get(keyOf(b))?.focus();
  };

  return (
    <div className="pr-sounds">
      <div className="pr-sounds-label">{t("Sounds")}</div>
      <div className="pr-sounds-track">
        {phonemes === undefined || blocks.length === 0 ? (
          <p className="pr-sounds-empty">{notes.length ? t("The sounds show here once the voice has sung these notes.") : t("Add notes to see the sounds they sing.")}</p>
        ) : (
          <div className="pr-sounds-inner" style={{ width, transform: `translateX(${-scrollLeft}px)` }}>
            {blocks.map((b) => {
              const shown = drag?.block && keyOf(drag.block) === keyOf(b) ? drag : pending && keyOf(pending.block) === keyOf(b) ? pending : null;
              const leadShift = shown?.mode === "lead" ? shown.dx : 0;
              const fadeShift = shown?.mode === "overlap" ? shown.dx : 0;
              const left = xOf(b.begin) + leadShift;
              const right = xOf(b.end);
              const consonant = Math.max(0, xOf(b.noteStart) - left);
              const fade = Math.max(0, xOf(b.begin + b.overlap) - xOf(b.begin) + fadeShift);
              const edited = !isAutomatic(b.edit);
              const leadMs = Math.round((b.noteStart - b.begin) * 1000);
              const startsAt = t(leadMs >= 0 ? "starts {ms} ms before the note" : "starts {ms} ms after the note", { ms: Math.abs(leadMs) });
              return (
                <button
                  key={keyOf(b)}
                  ref={(el) => {
                    if (el) blockRefs.current.set(keyOf(b), el);
                    else blockRefs.current.delete(keyOf(b));
                  }}
                  type="button"
                  className="pr-sound"
                  data-edited={edited}
                  data-missing={b.alias === ""}
                  data-dragging={!!drag && keyOf(drag.block) === keyOf(b)}
                  style={{ left, width: Math.max(14, right - left - 1) }}
                  aria-label={`${b.alias || t("No sound")}${edited ? t(", edited") : ""}: ${startsAt}`}
                  title={[b.alias || t("No sound for this lyric"), startsAt, crossfades && t("crossfade {ms} ms", { ms: Math.round(b.overlap * 1000) }), edited && t("edited (double-click to reset)")].filter(Boolean).join(" · ")}
                  onPointerDown={(e) => onPointerDown(e, b)}
                  onPointerMove={onPointerMove}
                  onPointerUp={onPointerUp}
                  onPointerCancel={() => setDrag(null)}
                  onClick={(e) => onClick(e, b)}
                  onDoubleClick={() => {
                    setPicking(null);
                    if (edited) commitEdit(b, null, "Reset Sound");
                  }}
                  onKeyDown={(e) => onKeyDown(e, b)}
                >
                  <span className="pr-sound-consonant" style={{ width: Math.min(consonant, right - left) }} aria-hidden="true" />
                  {crossfades && (b.k > 0 || b.overlap > 0) ? <span className="pr-sound-fade" style={{ width: fade }} aria-hidden="true" /> : null}
                  <span className="pr-sound-name">{b.alias || "?"}</span>
                  <span className="pr-sound-edge" data-part="edge" aria-hidden="true" />
                  {crossfades && (b.overlap > 0 || b.k > 0) ? <span className="pr-sound-fade-handle" data-part="fade" style={{ left: fade }} aria-hidden="true" /> : null}
                </button>
              );
            })}
          </div>
        )}
      </div>
      {picking && kind === "diffsinger" && picking.block.word !== undefined && (
        <SpellingEditor
          trackId={trackId}
          clipId={clipId}
          voicePath={voicePath}
          anchor={picking.anchor}
          word={notes[picking.block.word]?.lyric ?? ""}
          current={spellingOf(blocks, picking.block.word)}
          edited={!!editsOf(notes[picking.block.word] ?? { pitch: 0, start: 0, length: 0, velocity: 0 })[0]?.sound}
          onSpell={(spelling) => {
            const word = picking.block.word!;
            closePicker();
            onCommit(withSpelling(notes, word, spelling), spelling ? "Spell Word" : "Automatic Spelling");
          }}
          onClose={closePicker}
        />
      )}
      {picking && kind === "utau" && (
        <SoundPicker
          trackId={trackId}
          clipId={clipId}
          voicePath={voicePath}
          anchor={picking.anchor}
          current={picking.block.alias}
          lyric={notes[picking.block.note]?.lyric ?? ""}
          edited={!!picking.block.edit?.sound}
          onPick={(sound) => {
            const b = picking.block;
            closePicker();
            if (sound !== (b.edit?.sound ?? "")) commitEdit(b, { sound }, sound ? "Pick Sound" : "Automatic Sound");
          }}
          onClose={closePicker}
        />
      )}
    </div>
  );
}
