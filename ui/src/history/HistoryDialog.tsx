import { useEffect, useRef } from "react";
import { send } from "../bridge/client";
import type { UndoHistory } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { historyRows } from "./history";
import "./history.css";

/**
 * Undo history (arranging step 7a; Edit → Undo History…, Ctrl+Alt+Z): every step by name, oldest
 * first. Click one to go back (or forward) to just after it; "Song opened" undoes everything.
 * Undone steps stay listed, dimmed, until a new edit replaces them, as Ctrl+Y would.
 */
export function HistoryDialog({ history, onClose, onError }: { history: UndoHistory; onClose: () => void; onError: (message: string) => void }) {
  const rows = historyRows(history);
  const currentRef = useRef<HTMLButtonElement>(null);

  // Keep the current step in view as it moves.
  const current = rows.findIndex((r) => r.state === "current");
  useEffect(() => {
    currentRef.current?.scrollIntoView({ block: "nearest" });
  }, [current, rows.length]);

  const jump = async (row: { steps: number; to: number }) => {
    if (row.steps === 0) return;
    const reply = await send({ type: "edit.jump", to: row.to });
    if (!reply.ok && reply.error) onError(reply.error);
  };

  return (
    <Dialog title="Undo History" className="history-dialog" actions={[{ label: "Close", kind: "primary", onClick: onClose }]} onCancel={onClose}>
      <ol className="history-list" aria-label="Undo history">
        {rows.map((row, i) => (
          <li key={i}>
            <button
              type="button"
              ref={row.state === "current" ? currentRef : undefined}
              className="history-step"
              data-state={row.state}
              aria-current={row.state === "current" ? "step" : undefined}
              onClick={() => void jump(row)}
            >
              <span className="history-name">{row.name}</span>
              {row.state === "current" && <span className="history-now">Now</span>}
            </button>
            {i === 0 && history.earlier > 0 && (
              <p className="history-earlier">
                {history.earlier} earlier {history.earlier === 1 ? "step" : "steps"} not listed
              </p>
            )}
          </li>
        ))}
      </ol>
      <p className="history-hint">Click a step to go back to just after it. Steps after it stay here, dimmed, until you make a new edit.</p>
    </Dialog>
  );
}
