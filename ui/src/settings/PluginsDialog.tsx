import { useEffect, useState } from "react";
import { on, send } from "../bridge/client";
import type { KnownPlugin, SkippedPlugin } from "../bridge/protocol";
import { Dialog } from "../components/Dialog";
import { pieces, t } from "../i18n/i18n";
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
  const [skipped, setSkipped] = useState<SkippedPlugin[]>([]);
  const [stopping, setStopping] = useState(false);

  const loadFolders = () => send({ type: "plugins.folders" }).then((r) => r.ok && setFolders(r.folders));

  useEffect(() => {
    loadFolders();
    send({ type: "plugins.list" }).then((r) => r.ok && setSkipped(r.skipped));
    return on("plugins.scanProgress", (p) => setScan(p));
  }, []);

  const startScan = async (retrySkipped = false) => {
    setMessage(null);
    setStopping(false);
    setScan({ name: "", progress: 0 });
    const reply = await send({ type: "plugins.scan", retrySkipped });
    setScan(null);
    if (!reply.ok) return setMessage(reply.error);
    onPluginsChanged(reply.plugins);
    setSkipped(reply.skipped);
    const found = reply.count === 1 ? t("Found 1 plugin.") : t("Found {count} plugins.", { count: reply.count });
    const n = reply.newlySkipped.length;
    setMessage(n === 0 ? found : `${found} ${t("Skipped {count} that crashed or froze while being checked (Label kept running).", { count: n })}`);
  };

  const stopScan = () => {
    setStopping(true);
    send({ type: "plugins.cancelScan" });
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
      title={t("Plugins")}
      onCancel={scan ? undefined : onClose}
      actions={[
        { label: t("Add Folder…"), onClick: addFolder },
        scan
          ? { label: stopping ? t("Stopping…") : t("Stop Scan"), onClick: () => !stopping && stopScan() }
          : { label: t("Scan for Plugins"), onClick: () => startScan() },
        { label: t("Done"), kind: "primary", onClick: onClose },
      ]}
    >
      <div className="settings-form plugins-dialog">
        {scan ? (
          <>
            <div className="export-progress" role="progressbar" aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(scan.progress * 100)}>
              <div className="export-progress-fill" style={{ transform: `scaleX(${scan.progress})` }} />
            </div>
            <p className="settings-note export-note">{scan.name ? t("Checking {name}", { name: scan.name.split(/[\\/]/).pop() ?? "" }) : t("Starting…")}</p>
          </>
        ) : plugins.length === 0 ? (
          <p className="plugins-empty">
            {pieces("No plugins yet. {scan} looks in the standard VST3 and CLAP folders; use {add} if yours are installed elsewhere.").map((p, i) =>
              typeof p === "string" ? p : <strong key={i}>{p.slot === "scan" ? t("Scan for Plugins") : t("Add Folder…")}</strong>,
            )}
          </p>
        ) : (
          <div className="plugins-list">
            <PluginGroup title={t("Instruments")} plugins={instruments} />
            <PluginGroup title={t("Effects")} plugins={effects} />
          </div>
        )}

        {message && <p className="settings-note export-note" role="status">{message}</p>}

        {skipped.length > 0 && !scan && (
          <section className="plugins-skipped" aria-label={t("Skipped plugins")}>
            <h3>
              {t("Skipped")} <span>{skipped.length}</span>
            </h3>
            <p className="plugins-skipped-note">{t("These crashed or froze while Label checked them, so they aren't offered. An update from the maker may fix them.")}</p>
            <ul>
              {skipped.map((p) => (
                <li key={p.file} title={p.file}>
                  <span>{p.name}</span>
                  <span className="plugins-vendor">
                    {[p.reason.startsWith(p.name) ? p.reason.slice(p.name.length).trim() : p.reason, skippedFormat(p.file)].filter(Boolean).join(" · ")}
                  </span>
                </li>
              ))}
            </ul>
            <button type="button" className="dialog-button dialog-button-default" onClick={() => startScan(true)}>{t("Try Again")}</button>
          </section>
        )}

        <details className="plugins-folders">
          <summary>{t("Folders scanned ({count})", { count: folders.length })}</summary>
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

/** A skipped plugin was never loaded: its file says which format it is (one plugin often comes in two). */
const skippedFormat = (file: string) => (/\.vst3$/i.test(file) ? "VST3" : /\.clap$/i.test(file) ? "CLAP" : "");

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
            <span className="plugins-vendor">{[p.vendor, p.format].filter(Boolean).join(" · ")}</span>
          </li>
        ))}
      </ul>
    </section>
  );
}
