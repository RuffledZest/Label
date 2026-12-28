import { useEffect, useRef, useState } from "react";
import { send } from "../bridge/client";
import type { UndoHistory } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { stepText } from "../i18n/engineText";
import { t } from "../i18n/i18n";
import { historyRows } from "./history";
import { KeyList } from "./KeyList";
import "./history.css";

/**
 * Undo history (arranging step 7a; Edit → Undo History…, Ctrl+Alt+Z): every step by name, oldest
 * first. Click one to go back (or forward) to just after it; "Song opened" undoes everything.
 * Undone steps stay listed, dimmed, until a new edit replaces them, as Ctrl+Y would.
 */
export function HistoryDialog({ history, onClose, onError }: { history: UndoHistory; onClose: () => void; onError: (message: string) => void }) {
  const [tab, setTab] = useState<"changes" | "keys">("changes");
  const rows = historyRows(history);
  const currentRef = useRef<HTMLButtonElement>(null);

  // Keep the current step in view as it moves.
  const current = rows.findIndex((r) => r.state === "current");
  useEffect(() => {
    currentRef.current?.scrollIntoView({ block: "nearest" });
  }, [current, rows.length, tab]);

  const jump = async (row: { steps: number; to: number }) => {
    if (row.steps === 0) return;
    const reply = await send({ type: "edit.jump", to: row.to });
    if (!reply.ok && reply.error) onError(reply.error);
  };

  return (
    <Dialog title={t("Undo History")} className="history-dialog" actions={[{ label: t("Close"), kind: "primary", onClick: onClose }]} onCancel={onClose}>
      <div className="history-tabs" role="tablist" aria-label={t("Undo History")}
        onKeyDown={(e) => {
          if (e.key !== "ArrowLeft" && e.key !== "ArrowRight") return;
          e.preventDefault();
          const next = tab === "changes" ? "keys" : "changes";
          setTab(next);
          document.getElementById(`history-tab-${next}`)?.focus();
        }}>
        {(["changes", "keys"] as const).map((id) => (
          <button key={id} type="button" role="tab" id={`history-tab-${id}`} aria-selected={tab === id} aria-controls="history-panel" tabIndex={tab === id ? 0 : -1} onClick={() => setTab(id)}>
            {id === "changes" ? t("Changes") : t("Keys pressed")}
          </button>
        ))}
      </div>
      <div role="tabpanel" id="history-panel" aria-labelledby={`history-tab-${tab}`}>
      {tab === "keys" ? <KeyList /> : <>
      <ol className="history-list" aria-label={t("Undo history")}>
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
              <span className="history-name">{i === 0 ? t("Song opened") : stepText(row.name)}</span>
              {row.state === "current" && <span className="history-now">{t("Now")}</span>}
            </button>
            {i === 0 && history.earlier > 0 && (
              <p className="history-earlier">
                {history.earlier === 1 ? t("1 earlier step not listed") : t("{count} earlier steps not listed", { count: history.earlier })}
              </p>
            )}
          </li>
        ))}
      </ol>
      <p className="history-hint">{t("Click a step to go back to just after it. Steps after it stay here, dimmed, until you make a new edit.")}</p>
      </>}
      </div>
    </Dialog>
  );
}
