// The Label Vocal plugin's window (M7 step 4): Label's Vocal Editor on the plugin's one part,
// inside another DAW. The C++ side is engine/plugin/PluginBridge.cpp; main.tsx starts this instead
// of App when the window says it is the plugin's.

import { useCallback, useEffect, useMemo, useState } from "react";
import { isConnected, on, send, sendDroppedFiles } from "../bridge/client";
import type { LabelVocalState, MidiClipState } from "../bridge/protocol";
import { VoiceRow } from "../arrange/TrackHeader";
import { Notice } from "../components/Dialog";
import { ContextMenuHost } from "../components/ContextMenu";
import { PartEditor, type EditorTrack } from "../pianoroll/PianoRoll";
import { useDesktopBehaviour } from "../state/useDesktopBehaviour";
import "../arrange/arrange.css";
import "../transport/transport.css";
import "./plugin.css";

/** The part's id in the editor's commands (the plugin ignores it: it has one part). */
const PART = "part";
/** Label's first track colour. */
const COLOUR = "#5b8def";

function useLabelVocal(): LabelVocalState | null {
  const [state, setState] = useState<LabelVocalState | null>(null);
  useEffect(() => {
    if (!isConnected()) return;
    const off = on("plugin.state", setState);
    // The window stays hidden until ui.ready; events before that are dropped, so ask once.
    void send({ type: "ui.ready" });
    send({ type: "plugin.state" }).then((reply) => reply.ok && setState(reply.state));
    return off;
  }, []);
  return state;
}

export function PluginApp() {
  const state = useLabelVocal();
  const [notice, setNotice] = useState<string | null>(null);
  const [dropping, setDropping] = useState(false);
  const clearNotice = useCallback(() => setNotice(null), []);

  useDesktopBehaviour();
  useEffect(() => on("app.notice", ({ message }) => setNotice(message)), []);

  const run = useCallback(async (command: Parameters<typeof send>[0]) => {
    const reply = await send(command);
    if (!reply.ok) setNotice(reply.error);
  }, []);

  // The plugin keeps its own undo list: hosts can't take a plugin's edits into theirs.
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.target as HTMLElement).closest("input, textarea")) return;
      if (!(e.ctrlKey || e.metaKey)) return;
      const key = e.key.toLowerCase();
      if (key === "z" || key === "y") {
        e.preventDefault();
        void send({ type: key === "y" || e.shiftKey ? "edit.redo" : "edit.undo" });
      }
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, []);

  const track = useMemo<EditorTrack | null>(
    () =>
      state && {
        id: PART,
        kind: "vocal",
        name: state.voice?.name ?? "Label Vocal",
        colour: COLOUR,
        vocal: {
          voice: state.voice,
          phrases: state.phrases,
          rendered: state.rendered,
          silent: state.silent,
          missing: state.missing,
          unplayable: state.unplayable,
          expression: state.expression,
          language: state.language,
          view: state.view,
          phonemes: { [PART]: state.phonemes },
        },
      },
    [state],
  );

  const clip = useMemo<MidiClipState | null>(
    () =>
      state && {
        id: PART,
        kind: "midi",
        name: "Label Vocal",
        start: 0,
        length: 0,
        offset: 0,
        notes: state.notes,
        curves: state.curves as MidiClipState["curves"],
      },
    [state],
  );

  const host = useMemo(() => (state ? { kind: "plugin" as const, tempo: state.tempo } : undefined), [state]);

  if (!state || !track || !clip) return <div className="lv-app" aria-busy="true" />;

  return (
    <div
      className="lv-app"
      data-dropping={dropping}
      onDragOver={(e) => {
        if (!e.dataTransfer.types.includes("Files")) return;
        e.preventDefault();
        e.dataTransfer.dropEffect = "copy";
        setDropping(true);
      }}
      onDragLeave={(e) => {
        if (!e.currentTarget.contains(e.relatedTarget as Node | null)) setDropping(false);
      }}
      onDrop={(e) => {
        e.preventDefault();
        setDropping(false);
        if (!sendDroppedFiles(e.dataTransfer.files, { time: 0 })) setNotice("Use Import MIDI… to bring in a MIDI file.");
      }}
    >
      <header className="lv-bar">
        <span className="lv-name">Label Vocal</span>
        <div className="lv-voice">
          <VoiceRow track={track} onNotice={setNotice} find={{ clips: [clip], onOpenClip: () => {} }} />
        </div>
        <span className="lv-spacer" />
        <button
          type="button"
          className="text-button"
          onClick={() => run({ type: "vocal.importMidi" })}
          title="Use a MIDI file's notes and lyrics (or drop one on the window)"
        >
          Import MIDI…
        </button>
        <div className="lv-history" role="group" aria-label="Undo">
          <button
            type="button"
            className="icon-button"
            disabled={!state.canUndo}
            onClick={() => run({ type: "edit.undo" })}
            aria-label={state.canUndo ? `Undo ${state.undoName}` : "Undo"}
            title={state.canUndo ? `Undo ${state.undoName} (Ctrl+Z)` : "Nothing to undo"}
          >
            <svg viewBox="0 0 16 16" aria-hidden="true">
              <path d="M5.5 3.5L2.5 6.5l3 3M2.5 6.5h7a4 4 0 010 8h-2" />
            </svg>
          </button>
          <button
            type="button"
            className="icon-button"
            disabled={!state.canRedo}
            onClick={() => run({ type: "edit.redo" })}
            aria-label={state.canRedo ? `Redo ${state.redoName}` : "Redo"}
            title={state.canRedo ? `Redo ${state.redoName} (Ctrl+Y)` : "Nothing to redo"}
          >
            <svg viewBox="0 0 16 16" aria-hidden="true">
              <path d="M10.5 3.5l3 3-3 3M13.5 6.5h-7a4 4 0 000 8h2" />
            </svg>
          </button>
        </div>
      </header>

      {state.newerVersion !== null && (
        <p className="lv-banner" role="status">
          This part was saved by a newer Label Vocal. You can edit it here; what the newer version added is kept.
        </p>
      )}

      <div className="lv-editor">
        <PartEditor
          track={track}
          clip={clip}
          bpm={host!.tempo[1] ?? 120}
          timeSignature={state.timeSignature}
          host={host}
          onClose={() => {}}
          onNotice={setNotice}
        />
        {state.notes.length === 0 && (
          <div className="lv-empty" role="status">
            <p className="lv-empty-title">No notes yet</p>
            <p>Click in the grid to add a note, then double-click it to type its lyric.</p>
            <p>Or drop a MIDI file with lyrics here.</p>
          </div>
        )}
      </div>

      {dropping && (
        <div className="lv-drop" aria-hidden="true">
          <span>Drop a MIDI file to use its notes and lyrics</span>
        </div>
      )}

      <ContextMenuHost />
      {notice && <Notice message={notice} onDone={clearNotice} />}
    </div>
  );
}
