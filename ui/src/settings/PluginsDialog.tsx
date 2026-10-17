import { useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import type { KnownPlugin } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import "./settings.css";

/** File → Plugins: the third-party plugins Label knows about, and scanning for more. */
export function PluginsDialog({ plugins, onPluginsChanged, onClose }: {
  plugins: KnownPlugin[];
  onPluginsChanged: (plugins: KnownPlugin[]) => void;
  onClose: () => void;
}) {
  const [folders, setFolders] = useState<string[]>([]);
  const [scan, setScan] = useState<{ name: string; progress: number } | null>(null);
  const [message, setMessage] = useState<string | null>(null);

  const loadFolders = () => send({ type: "plugins.folders" }).then((r) => r.ok && setFolders(r.folders));

  useEffect(() => {
    loadFolders();
    return on("plugins.scanProgress", (p) => setScan(p));
  }, []);

  const startScan = async () => {
    setMessage(null);
    setScan({ name: "", progress: 0 });
    const reply = await send({ type: "plugins.scan" });
    setScan(null);
    if (!reply.ok) return setMessage(reply.error);
    onPluginsChanged(reply.plugins);
    setMessage(`Found ${reply.count} plugin${reply.count === 1 ? "" : "s"}.`);
  };

  const addFolder = async () => {
    const reply = await send({ type: "plugins.addFolder" });
    if (reply.ok && reply.folder) {
      await loadFolders();
      startScan();
    }
  };

  const instruments = plugins.filter((p) => p.instrument);
  const effects = plugins.filter((p) => !p.instrument);

  return (
    <Dialog
      title="Plugins"
      onCancel={scan ? undefined : onClose}
      actions={[
        { label: "Add Folder…", onClick: addFolder },
        { label: scan ? "Scanning…" : "Scan for Plugins", onClick: () => !scan && startScan() },
        { label: "Done", kind: "primary", onClick: onClose },
      ]}
    >
      <div className="settings-form plugins-dialog">
        {scan ? (
          <>
            <div className="export-progress" role="progressbar" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(scan.progress * 100)}>
              <div className="export-progress-fill" style={{ transform: `scaleX(${scan.progress})` }} />
            </div>
            <p className="settings-note export-note">{scan.name ? `Checking ${scan.name.split(/[\\/]/).pop()}` : "Starting…"}</p>
          </>
        ) : plugins.length === 0 ? (
          <p className="plugins-empty">
            No plugins yet. <strong>Scan for Plugins</strong> looks in the standard VST3 folders; use <strong>Add Folder…</strong> if
            yours are installed elsewhere.
          </p>
        ) : (
          <div className="plugins-list">
            <PluginGroup title="Instruments" plugins={instruments} />
            <PluginGroup title="Effects" plugins={effects} />
          </div>
        )}

        {message && <p className="settings-note export-note" role="status">{message}</p>}

        <details className="plugins-folders">
          <summary>Folders scanned ({folders.length})</summary>
          <ul>
            {folders.map((f) => (
              <li key={f}>{f}</li>
            ))}
          </ul>
        </details>
      </div>
    </Dialog>
  );
}

function PluginGroup({ title, plugins }: { title: string; plugins: KnownPlugin[] }) {
  if (plugins.length === 0) return null;
  return (
    <section>
      <h3>
        {title} <span>{plugins.length}</span>
      </h3>
      <ul>
        {plugins.map((p) => (
          <li key={p.id}>
            <span>{p.name}</span>
            <span className="plugins-vendor">{p.vendor}</span>
          </li>
        ))}
      </ul>
    </section>
  );
}
