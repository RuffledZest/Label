import { useState } from "react";
import { send } from "../bridge/client";
import type { AiProtocol, AiSettings } from "../bridge/protocol";
import { desktopOf } from "../settings/system";

// Which AI the assistant talks to, and its key (docs/plan-ai.md). The key goes to the system's
// credential store; this form never sees a saved key again, only whether there is one.

const claudeModels = ["claude-opus-5-5", "claude-sonnet-5-5", "claude-haiku-5-5"];
const efforts: [string, string][] = [["", "Model default"], ["low", "Low"], ["medium", "Medium"], ["high", "High"], ["xhigh", "Extra high"], ["max", "Max"]];

function keyStore() {
  switch (desktopOf(navigator.userAgent)) {
    case "windows": return "Windows Credential Manager";
    case "mac": return "your Keychain";
    default: return null;
  }
}

type Props = {
  settings: AiSettings;
  onSaved: (settings: AiSettings) => void;
  onClose: () => void;
};

export function AssistantSettings({ settings, onSaved, onClose }: Props) {
  const [protocol, setProtocol] = useState<AiProtocol>(settings.protocol);
  const [baseUrl, setBaseUrl] = useState(settings.baseUrl);
  const [model, setModel] = useState(settings.model);
  const [effort, setEffort] = useState(settings.effort);
  const [fallback, setFallback] = useState(settings.fallback);
  const [key, setKey] = useState("");
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);

  const anthropic = protocol === "anthropic";
  const store = keyStore();

  const chooseProtocol = (p: AiProtocol) => {
    const d = settings.defaults[p];
    setProtocol(p);
    setBaseUrl(d.baseUrl);
    setModel(d.model);
    setEffort(d.effort);
  };

  const save = async (removeKey = false) => {
    setBusy(true);
    setError(null);
    let reply = await send({ type: "ai.setSettings", protocol, baseUrl, model, effort: anthropic ? effort : "", fallback });
    if (reply.ok && (key.trim() || removeKey)) reply = await send({ type: "ai.setKey", key: removeKey ? "" : key });
    setBusy(false);
    if (!reply.ok) return setError(reply.error);
    setKey("");
    onSaved(reply.settings);
    if (!removeKey) onClose();
  };

  return (
    <form className="assistant-settings" onSubmit={(e) => { e.preventDefault(); save(); }} aria-busy={busy}>
      <p className="assistant-settings-intro">
        The assistant uses your own AI account. Label sends it your request and a description of the song, and runs the changes it asks for.
      </p>

      <label className="settings-row">
        <span>Provider</span>
        <select value={protocol} onChange={(e) => chooseProtocol(e.target.value as AiProtocol)}>
          <option value="anthropic">Anthropic (Claude)</option>
          <option value="openai">OpenAI-compatible</option>
        </select>
      </label>
      {!anthropic && <p className="assistant-settings-note">OpenAI, Gemini, Qwen, or a model on this computer in Ollama or LM Studio.</p>}

      <label className="settings-row">
        <span>Address</span>
        <input type="url" value={baseUrl} onChange={(e) => setBaseUrl(e.target.value)} spellCheck={false} required />
      </label>

      <label className="settings-row">
        <span>Model</span>
        <input type="text" value={model} onChange={(e) => setModel(e.target.value)} list={anthropic ? "assistant-claude-models" : undefined}
          placeholder={anthropic ? "" : "The model's name at your provider"} spellCheck={false} required />
      </label>
      <datalist id="assistant-claude-models">
        {claudeModels.map((m) => <option key={m} value={m} />)}
      </datalist>

      {anthropic && (
        <>
          <label className="settings-row">
            <span>Effort</span>
            <select value={effort} onChange={(e) => setEffort(e.target.value)}>
              {efforts.map(([value, label]) => <option key={value} value={value}>{label}</option>)}
            </select>
          </label>
          <label className="settings-row assistant-settings-check">
            <span />
            <span>
              <input type="checkbox" checked={fallback} onChange={(e) => setFallback(e.target.checked)} />
              If Claude declines for safety, try another Claude model
            </span>
          </label>
        </>
      )}

      <label className="settings-row">
        <span>Key</span>
        <input type="password" value={key} onChange={(e) => setKey(e.target.value)} autoComplete="off" spellCheck={false}
          placeholder={settings.hasKey ? "Saved. Paste a new one to replace it" : anthropic ? "Paste your API key" : "Only if your provider needs one"} />
      </label>
      <p className="assistant-settings-note">
        {settings.keysPersistent && store
          ? `Kept in ${store}, never in your songs.`
          : "Kept until Label closes (saving keys on Linux comes later), never in your songs."}
        {settings.hasKey && (
          <>
            {" "}
            <button type="button" className="assistant-link" onClick={() => save(true)} disabled={busy}>Remove the saved key</button>
          </>
        )}
      </p>

      <AgentsSection settings={settings} onSaved={onSaved} />

      {error && <p className="assistant-error" role="alert">{error}</p>}

      <div className="assistant-settings-actions">
        <button type="button" className="dialog-button" onClick={onClose}>Cancel</button>
        <button type="submit" className="dialog-button dialog-button-primary" disabled={busy}>Save</button>
      </div>
    </form>
  );
}

/** Your own agent (Claude Code, Codex, ...) using the same tools through LabelMCP. Applies at once. */
function AgentsSection({ settings, onSaved }: { settings: AiSettings; onSaved: (s: AiSettings) => void }) {
  const [copied, setCopied] = useState(false);
  const command = `claude mcp add label -- "${settings.agentHelper}"`;

  const toggle = async (on: boolean) => {
    const reply = await send({ type: "ai.setAgents", on });
    if (reply.ok) onSaved(reply.settings);
  };

  const copy = async () => {
    try {
      await navigator.clipboard.writeText(command);
      setCopied(true);
      setTimeout(() => setCopied(false), 1500);
    } catch {
      setCopied(false);
    }
  };

  return (
    <section className="assistant-agents" aria-labelledby="assistant-agents-title">
      <h3 id="assistant-agents-title">Your own agent</h3>
      <label className="assistant-agents-switch">
        <input type="checkbox" checked={settings.agents} onChange={(e) => toggle(e.target.checked)} />
        Let AI agents on this computer use Label
      </label>
      <p className="assistant-settings-note">
        Agents like Claude Code or Codex get the same tools as the assistant, through a helper that talks to Label on this computer only. They
        can't delete your own tracks or clips.
      </p>
      {settings.agents && (
        <>
          <p className="assistant-settings-note">Add Label to Claude Code with:</p>
          <div className="assistant-command">
            <code>{command}</code>
            <button type="button" className="text-button" onClick={copy}>{copied ? "Copied" : "Copy"}</button>
          </div>
        </>
      )}
    </section>
  );
}
