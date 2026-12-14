import { useState } from "react";
import { send } from "../bridge/client";
import { Dialog } from "../components/Dialog";
import { refreshTrackTemplates, useTrackTemplates } from "./trackTemplates";
import "./templates.css";

/**
 * + Track → Track Templates… (arranging step 7b): the user's track templates. Click one to add it
 * at the end of the song, as the menu does; Delete… asks first, then removes it for good.
 */
export function TrackTemplatesDialog({ onClose, onNotice }: { onClose: () => void; onNotice: (message: string) => void }) {
  const templates = useTrackTemplates();
  const [deleting, setDeleting] = useState<string | null>(null);

  const add = async (name: string) => {
    const reply = await send({ type: "track.add", template: name });
    if (!reply.ok) onNotice(reply.error);
    onClose();
  };

  const remove = async (name: string) => {
    setDeleting(null);
    const reply = await send({ type: "trackTemplate.delete", name });
    if (!reply.ok) onNotice(reply.error);
    await refreshTrackTemplates();
  };

  return (
    <Dialog title="Track Templates" className="templates-dialog" actions={[{ label: "Close", onClick: onClose }]} onCancel={onClose}>
      {templates.length === 0 ? (
        <p className="templates-note">None yet. A track's colour-bar menu → Save as Track Template… keeps its sound, effects and mix as one.</p>
      ) : (
        <ul className="templates-list" aria-label="Your track templates">
          {templates.map((name) => (
            <li key={name} className="template-row">
              <button type="button" className="template" onClick={() => void add(name)}>
                <span className="template-name">{name}</span>
              </button>
              {deleting === name ? (
                <span className="template-confirm">
                  <button type="button" className="template-delete" data-danger="true" onClick={() => void remove(name)}>
                    Delete
                  </button>
                  <button type="button" className="template-delete" onClick={() => setDeleting(null)}>
                    Keep
                  </button>
                </span>
              ) : (
                <button type="button" className="template-delete" aria-label={`Delete track template ${name}`} onClick={() => setDeleting(name)}>
                  Delete…
                </button>
              )}
            </li>
          ))}
        </ul>
      )}
      <p className="templates-note">Click one to add it at the end of the song.</p>
    </Dialog>
  );
}
