import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { t } from "../i18n/i18n";
import { lyricLines, type LyricClip, type LyricLine } from "./lyricLines";
import { barAt, beatAt, type Grid } from "../arrange/time";

/** Whether the sheet is open, kept while the editor switches clips (it remounts per clip). */
let open = false;
export const lyricSheetOpen = () => open;
export const rememberLyricSheet = (value: boolean) => {
  open = value;
};

/** The line to focus once the editor has opened another clip (a line there was chosen). */
let pendingFocus: { clipId: string; index: number } | null = null;

type Props = {
  trackId: string;
  clips: LyricClip[];
  currentClipId: string;
  /** The song's tempo map (beats and bars of the lines). */
  timing: Grid;
  /** Bars of one length (the Label Vocal plugin, in the host's quarter notes); without it, the
      song's bars on `timing`, time-signature changes included. */
  beatsPerBar?: number;
  language: "ja" | "en";
  /** A line was chosen. `clicked`: by pointer (move the playhead there too). */
  onJump: (line: LyricLine, clicked: boolean) => void;
  /** The line is in another clip: open that one in the editor. */
  onOpenClip?: (clipId: string) => void;
  onNotice: (message: string) => void;
  onClose: () => void;
};

/**
 * The Lyric sheet: the track's words, one line per phrase, in time order across its clips. Editing
 * a line changes the lyrics of the notes under it (one undo step: Session's track.setLyricLine);
 * choosing a line shows its notes.
 */
export function LyricSheet(props: Props) {
  const lines = lyricLines(props.clips, props.timing, props.language);
  const list = useRef<HTMLOListElement>(null);
  const focusLine = (i: number) => list.current?.querySelectorAll<HTMLInputElement>("input")[i]?.focus();

  // Back from another clip: focus the line that was chosen there.
  useLayoutEffect(() => {
    if (!pendingFocus) return;
    const { clipId, index } = pendingFocus;
    pendingFocus = null;
    const i = lines.findIndex((l) => l.notes.some((n) => n.clipId === clipId && n.index === index));
    if (i >= 0) focusLine(i);
    // Only when the sheet mounts.
  }, []);

  const choose = (line: LyricLine, clicked: boolean) => {
    const first = line.notes[0];
    if (first.clipId !== props.currentClipId && props.onOpenClip) {
      pendingFocus = first;
      props.onOpenClip(first.clipId);
      return;
    }
    props.onJump(line, clicked);
  };

  const commit = async (line: LyricLine, text: string) => {
    const reply = await send({ type: "track.setLyricLine", trackId: props.trackId, notes: line.notes, text });
    if (!reply.ok) {
      props.onNotice(reply.error);
      return false;
    }
    if (reply.created > 0)
      props.onNotice(t(reply.created > 1 ? "The line's last note was split for {count} more syllables." : "The line's last note was split for one more syllable.", { count: reply.created }));
    return true;
  };

  return (
    <aside className="lyric-sheet" aria-label={t("Lyric sheet")}>
      <header className="lyric-sheet-head">
        <h3>{t("Lyric sheet")}</h3>
        <span className="lyric-sheet-count">{lines.length === 1 ? t("1 line") : t("{count} lines", { count: lines.length })}</span>
        <button type="button" className="icon-button" aria-label={t("Close the lyric sheet")} title={t("Close")} onClick={props.onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true">
            <path d="M4 4l8 8M12 4l-8 8" />
          </svg>
        </button>
      </header>
      {lines.length === 0 ? (
        <p className="lyric-sheet-empty" role="status">
          {t("No sung notes yet. Each phrase of notes becomes a line here.")}
        </p>
      ) : (
        <>
          <p className="lyric-sheet-hint">
            {props.language === "en"
              ? t("Edit a line to change its notes' words. Enter: next line.")
              : t("Edit a line to change its notes' lyrics (kana or romaji; ー holds). Enter: next line.")}
          </p>
          <ol ref={list} className="lyric-sheet-lines">
            {lines.map((line, i) => (
              <LineRow
                // By position: a line keeps its field (and focus) when an edit renumbers the notes after it.
                key={i}
                line={line}
                bar={props.beatsPerBar ? Math.floor(beatAt(props.timing, line.start) / props.beatsPerBar + 1e-6) + 1 : barAt(props.timing, beatAt(props.timing, line.start) + 1e-6).bar}
                here={line.notes.some((n) => n.clipId === props.currentClipId)}
                onChoose={(clicked) => choose(line, clicked)}
                onCommit={(text) => commit(line, text)}
                onMove={(step) => focusLine(Math.max(0, Math.min(lines.length - 1, i + step)))}
              />
            ))}
          </ol>
        </>
      )}
    </aside>
  );
}

function LineRow(props: {
  line: LyricLine;
  bar: number;
  here: boolean;
  onChoose: (clicked: boolean) => void;
  onCommit: (text: string) => Promise<boolean>;
  onMove: (step: number) => void;
}) {
  const { line } = props;
  const [draft, setDraft] = useState(line.text);
  const editing = useRef(false);
  const clicked = useRef(false);
  const cancelled = useRef(false);

  // The song changed the line (an undo, a note edited in the grid): show it, unless it's being typed.
  useEffect(() => {
    if (!editing.current) setDraft(line.text);
  }, [line.text]);

  const finish = async () => {
    editing.current = false;
    if (cancelled.current) return void (cancelled.current = false);
    const text = draft.trim();
    if (text === line.text.trim()) return;
    if (!text || !(await props.onCommit(text))) setDraft(line.text);
  };

  return (
    <li className="lyric-line" data-here={props.here}>
      <span className="lyric-line-bar" aria-hidden="true">
        {props.bar}
      </span>
      <input
        className="lyric-line-text"
        aria-label={t(line.notes.length > 1 ? "Line at bar {bar}, {count} notes" : "Line at bar {bar}, 1 note", { bar: props.bar, count: line.notes.length })}
        value={draft}
        title={draft}
        spellCheck={false}
        onPointerDown={() => {
          clicked.current = true;
        }}
        onFocus={() => {
          editing.current = true;
          props.onChoose(clicked.current);
          clicked.current = false;
        }}
        onBlur={finish}
        onChange={(e) => setDraft(e.target.value)}
        onKeyDown={(e) => {
          // Typing here never reaches the editor's shortcuts (Delete, Space, N, P...).
          e.stopPropagation();
          if (e.key === "Enter" || (e.key === "ArrowDown" && !e.altKey)) {
            e.preventDefault();
            props.onMove(1);
            if (e.key === "Enter" && document.activeElement === e.currentTarget) e.currentTarget.blur(); // the last line
          } else if (e.key === "ArrowUp" && !e.altKey) {
            e.preventDefault();
            props.onMove(-1);
          } else if (e.key === "Escape") {
            e.preventDefault();
            setDraft(line.text);
            cancelled.current = true;
            e.currentTarget.blur();
          }
        }}
      />
    </li>
  );
}
