import { useEffect, useRef, useState } from "react";
import { on, send } from "../bridge/client";
import type { AiSettings, ProjectState } from "../bridge/protocol";
import { AssistantSettings } from "./AssistantSettings";
import { activityOf, entriesFrom, withNote, type Entry } from "./transcript";
import "./assistant.css";

// The AI assistant's chat panel (docs/plan-ai.md step 3), docked on the right. The engine runs the
// conversation and the tools; this shows it: what you asked, the AI's answer as it streams, a
// plain record of every change it made, questions before it deletes your work, Stop, and Undo.
// It stays mounted while closed, so a request keeps running (and is shown) if you close it.
// Each song keeps its own chat (in Label's app data, not in the song): opening a song shows its.

const suggestions = [
  "Make a 4-bar bass line at 90 BPM",
  "Add a vocal that sings “la la la” over the first two bars",
  "Turn the bass down 3 dB and put reverb on the vocal",
];

type Props = {
  open: boolean;
  project: ProjectState;
  /** What the user is looking at: told to the AI with each request. */
  selection: string[];
  editorClip: string | null;
  onClose: () => void;
};

export function Assistant({ open, project, selection, editorClip, onClose }: Props) {
  const [settings, setSettings] = useState<AiSettings | null>(null);
  const [showSettings, setShowSettings] = useState(false);
  const [entries, setEntries] = useState<Entry[]>([]);
  const [busy, setBusy] = useState(false);
  const [question, setQuestion] = useState<{ id: number; question: string; action?: string } | null>(null);
  const [draft, setDraft] = useState("");
  const [askError, setAskError] = useState<string | null>(null);
  const listRef = useRef<HTMLOListElement>(null);
  const inputRef = useRef<HTMLTextAreaElement>(null);
  const beatsPerBar = project.timeSignature[0] || 4;

  // Read afresh whenever the panel or its settings open: they can change while it's closed.
  useEffect(() => {
    if (open) send({ type: "ai.settings" }).then((r) => r.ok && setSettings(r.settings));
  }, [open, showSettings]);

  // The open song's chat: at start, and whenever another song opens (the engine says ai.chat).
  useEffect(() => {
    const load = () => send({ type: "ai.chat" }).then((r) => {
      if (r.ok) {
        setEntries(entriesFrom(r.entries, beatsPerBar));
        setQuestion(null);
      }
    });
    load();
    return on("ai.chat", load);
    // Bars are counted at load time; a later time-signature change doesn't rewrite old lines.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  // The engine's events: the answer streams into the last entry.
  useEffect(() => {
    const updateLast = (f: (e: Extract<Entry, { kind: "assistant" }>) => Entry) =>
      setEntries((list) => {
        const last = list[list.length - 1];
        return last?.kind === "assistant" ? [...list.slice(0, -1), f(last)] : list;
      });
    const offs = [
      on("ai.busy", ({ busy }) => setBusy(busy)),
      on("ai.text", ({ text }) => updateLast((e) => ({ ...e, text }))),
      on("ai.tool", (t) => {
        const a = activityOf(t, beatsPerBar);
        if (a) updateLast((e) => ({ ...e, activity: [...e.activity, a] }));
      }),
      on("ai.confirm", setQuestion),
      on("ai.note", ({ text }) => setEntries((list) => withNote(list, text))),
      on("ai.done", (d) => {
        setQuestion(null);
        updateLast((e) => ({ ...e, done: true, error: d.error, stopped: d.stopped, refused: d.refused }));
      }),
    ];
    return () => offs.forEach((off) => off());
  }, [beatsPerBar]);

  // Keep the newest message in view as it grows.
  useEffect(() => {
    const list = listRef.current;
    if (list) list.scrollTop = list.scrollHeight;
  }, [entries, question]);

  useEffect(() => {
    if (open && !showSettings) inputRef.current?.focus();
  }, [open, showSettings]);

  const ask = async (text: string) => {
    const t = text.trim();
    if (!t || busy) return;
    setAskError(null);
    // Shown first: the engine's first events can arrive before this command's reply does.
    setEntries((list) => [...list, { kind: "user", text: t }, { kind: "assistant", text: "", activity: [], done: false }]);
    const reply = await send({ type: "ai.ask", text: t, focus: { selection, editorClip } });
    if (!reply.ok) {
      setEntries((list) => list.slice(0, -2));
      return setAskError(reply.error);
    }
    setDraft("");
  };

  const newChat = async () => {
    if ((await send({ type: "ai.newChat" })).ok) {
      setEntries([]);
      setAskError(null);
    }
  };

  const answer = (yes: boolean) => {
    if (!question) return;
    send({ type: "ai.confirm", id: question.id, yes });
    setQuestion(null);
  };

  const last = entries[entries.length - 1];
  const canUndo = !busy && last?.kind === "assistant" && last.done && last.activity.some((a) => a.ok) && project.undoName.startsWith("AI: ");
  const needsSetup = settings !== null && !settings.hasKey && settings.protocol === "anthropic";

  // Closed: nothing of it on the page (its controls would still be found by find-in-page, screen
  // readers and Tab), but it stays mounted, so the conversation and a running request carry on.
  if (!open) return null;

  return (
    <aside className="assistant" aria-label="Assistant">
      <div className="assistant-bar">
        <span className="assistant-title">{showSettings ? "Assistant settings" : "Assistant"}</span>
        {!showSettings && (
          <>
            <button type="button" className="text-button" onClick={newChat} disabled={busy || entries.length === 0} title="Start a new conversation">New chat</button>
            <button type="button" className="text-button" onClick={() => setShowSettings(true)} disabled={busy}>Settings</button>
          </>
        )}
        <button type="button" className="icon-button" aria-label="Close the assistant" title="Close" onClick={onClose}>
          <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M4 4l8 8M12 4l-8 8" /></svg>
        </button>
      </div>

      {showSettings && settings ? (
        <AssistantSettings settings={settings} onSaved={setSettings} onClose={() => setShowSettings(false)} />
      ) : (
        <>
          <ol className="assistant-log" ref={listRef} aria-live="polite">
            {entries.length === 0 && (
              <li className="assistant-empty">
                {needsSetup ? (
                  <>
                    <p>The assistant uses your own AI. Add your Anthropic key, or choose another provider, to start.</p>
                    <button type="button" className="dialog-button dialog-button-primary" onClick={() => setShowSettings(true)}>Set up the assistant</button>
                  </>
                ) : (
                  <>
                    <p>Ask for music, arrangement or mix changes. Everything it does for one request is one undo step.</p>
                    {suggestions.map((s) => (
                      <button key={s} type="button" className="assistant-suggestion" onClick={() => { setDraft(s); inputRef.current?.focus(); }}>{s}</button>
                    ))}
                  </>
                )}
              </li>
            )}
            {entries.map((e, i) =>
              e.kind === "user" ? (
                <li key={i} className="assistant-user">{e.text}</li>
              ) : e.kind === "note" ? (
                <li key={i} className="assistant-note">{e.text}</li>
              ) : (
                <li key={i} className="assistant-reply" aria-busy={!e.done}>
                  {e.text ? <p className="assistant-text">{e.text}</p> : !e.done && <p className="assistant-thinking">Working on it…</p>}
                  {e.activity.length > 0 && (
                    <ul className="assistant-activity" aria-label="Changes">
                      {e.activity.map((a, j) => (
                        <li key={j} data-ok={a.ok} title={a.error}>
                          <span aria-hidden="true">{a.ok ? "✓" : "✕"}</span> {a.ok ? a.line : `${a.line}: didn't work`}
                        </li>
                      ))}
                    </ul>
                  )}
                  {e.stopped && <p className="assistant-meta">Stopped.</p>}
                  {e.refused && <p className="assistant-meta">The AI declined this request.</p>}
                  {e.error && <p className="assistant-error" role="alert">{e.error}</p>}
                </li>
              ),
            )}
            {question && (
              <li className="assistant-question" role="alertdialog" aria-label="The assistant asks">
                <p>{question.question}</p>
                <div>
                  <button type="button" className="dialog-button" onClick={() => answer(false)}>Keep it</button>
                  <button type="button" className="dialog-button dialog-button-danger" onClick={() => answer(true)}>{question.action || "Delete"}</button>
                </div>
              </li>
            )}
          </ol>

          {canUndo && (
            <button type="button" className="assistant-undo" onClick={() => send({ type: "edit.undo" })}>Undo these changes</button>
          )}
          {askError && <p className="assistant-error assistant-ask-error" role="alert">{askError}</p>}

          <form className="assistant-compose" onSubmit={(e) => { e.preventDefault(); ask(draft); }}>
            <textarea ref={inputRef} value={draft} rows={2} placeholder="Ask the assistant…" aria-label="Message to the assistant"
              onChange={(e) => setDraft(e.target.value)}
              onKeyDown={(e) => {
                if (e.key === "Enter" && !e.shiftKey && !e.nativeEvent.isComposing) {
                  e.preventDefault();
                  ask(draft);
                }
              }} />
            {busy ? (
              <button type="button" className="dialog-button" onClick={() => send({ type: "ai.stop" })}>Stop</button>
            ) : (
              <button type="submit" className="dialog-button dialog-button-primary" disabled={!draft.trim()}>Send</button>
            )}
          </form>
        </>
      )}
    </aside>
  );
}
