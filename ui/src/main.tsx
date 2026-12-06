import { StrictMode } from "react";
import { createRoot } from "react-dom/client";
import { App } from "./App";
import { PluginApp } from "./plugin/PluginApp";
import { startTestDriver } from "./testing/testDriver";
import "./styles.css";

// Does nothing unless a debug build was started by the end-to-end tests.
startTestDriver();

/** The Label Vocal plugin's window says so (engine/plugin/PluginBridge.cpp, initialisation data
    "mode"); it shows only the Vocal Editor. JUCE gives each initialisation value as a list. */
function isPluginWindow(): boolean {
  const mode = (window.__JUCE__?.initialisationData as Record<string, unknown> | undefined)?.mode;
  return Array.isArray(mode) ? mode.includes("plugin") : mode === "plugin";
}

createRoot(document.getElementById("root")!).render(<StrictMode>{isPluginWindow() ? <PluginApp /> : <App />}</StrictMode>);
