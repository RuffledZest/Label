import { Dialog } from "../components/Dialog";
import { shortcutGroups } from "./shortcuts";
import type { KeyOverrides } from "../keys/keymap";
import "./help.css";

/** Every shortcut on one sheet (? or F1, or the status bar's Shortcuts button), with the user's keys. */
export function ShortcutsDialog({ keys, onClose, onEdit }: { keys: KeyOverrides; onClose: () => void; onEdit: () => void }) {
  return (
    <Dialog
      title="Keyboard shortcuts"
      className="shortcuts-dialog"
      actions={[
        { label: "Change Shortcuts…", onClick: onEdit },
        { label: "Close", kind: "primary", onClick: onClose },
      ]}
      onCancel={onClose}
    >
      <div className="shortcuts-scroll" tabIndex={0} aria-label="Shortcuts">
      <div className="shortcuts">
        {shortcutGroups(keys).map((group, g) => (
          <section key={group.title} className="shortcut-group" aria-labelledby={`shortcut-group-${g}`}>
            <h3 id={`shortcut-group-${g}`}>{group.title}</h3>
            <dl>
              {group.items.map((s) => (
                <div key={s.keys + s.what} className="shortcut">
                  <dt>
                    <Keys text={s.keys} />
                  </dt>
                  <dd>{s.what}</dd>
                </div>
              ))}
            </dl>
          </section>
        ))}
      </div>
      </div>
    </Dialog>
  );
}

/** "Ctrl+Shift+S / Ctrl+Y": each key in a <kbd>, the joining words as plain text. Mouse actions
    ("Double-click a note") stay plain text. */
function Keys({ text }: { text: string }) {
  const looksLikeKeys = !/[a-z]{3,}/.test(text.replace(/Ctrl|Shift|Alt|Space|Home|Enter|Escape|Delete/g, ""));
  if (!looksLikeKeys) return <span className="shortcut-gesture">{text}</span>;
  return (
    <>
      {text.split(" / ").map((alt, i) => (
        <span key={i}>
          {i > 0 && <span className="shortcut-or"> or </span>}
          {alt.split("+").map((k, j) => (
            <span key={j}>
              {j > 0 && "+"}
              <kbd>{k}</kbd>
            </span>
          ))}
        </span>
      ))}
    </>
  );
}
