import { useCallback, useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { t } from "../i18n/i18n";
import "./songNotes.css";

/** As long as the notes can be (engine/daw/SongNotes.h). */
const maxLength = 50000;

/** The user's own text about the song (File → Song Notes…): ideas, chords, what's left to mix. Kept
    a moment after each pause in typing and when the window closes, however it's closed, so nothing
    typed is lost; what's typed while it's open is one undo step. */
export function SongNotesDialog({ notes, onClose, onError }: { notes: string; onClose: () => void; onError: (message: string) => void }) {
  const [text, setText] = useState(notes);
  const box = useRef<HTMLTextAreaElement>(null);
  const latest = useRef(notes);
  const kept = useRef(notes);
  const started = useRef(false);

  const keep = useCallback(() => {
    if (latest.current === kept.current) return;
    kept.current = latest.current;
    const gesture = started.current ? "update" : "start";
    started.current = true;
    void send({ type: "song.setNotes", text: latest.current, gesture }).then((r) => {
      if (!r.ok) onError(r.error);
    });
  }, [onError]);

  // The dialog puts the focus on its button first; the text is what it's opened for.
  useEffect(() => {
    box.current?.focus();
    box.current?.setSelectionRange(latest.current.length, latest.current.length);
  }, []);
  useEffect(() => {
    const pause = setTimeout(keep, 600);
    return () => clearTimeout(pause);
  }, [text, keep]);
  // Closed, or the song with it.
  useEffect(() => {
    return () => keep();
  }, [keep]);

  return (
    <Dialog title={t("Song Notes")} className="song-notes" actions={[{ label: t("Done"), kind: "primary", onClick: onClose }]} onCancel={onClose}>
      <textarea
        ref={box}
        aria-label={t("Song Notes")}
        placeholder={t("Ideas, chords, what's left to mix… saved with the song.")}
        maxLength={maxLength}
        value={text}
        onChange={(e) => {
          latest.current = e.target.value;
          setText(e.target.value);
        }}
      />
    </Dialog>
  );
}
