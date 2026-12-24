import { StrictMode } from "react";
import { createRoot } from "react-dom/client";
import { App } from "./App";
import { PluginApp } from "./plugin/PluginApp";
import { startTestDriver } from "./testing/testDriver";
import { guardComposition } from "./i18n/composing";
import { isLanguage, setLanguage } from "./i18n/i18n";
import { startWithUiSize } from "./settings/uiSize";
import "./styles.css";
import "./components/controls.css";

// Does nothing unless a debug build was started by the end-to-end tests.
startTestDriver();

/** The Label Vocal plugin's window says so (engine/plugin/PluginBridge.cpp, initialisation data
    "mode"); it shows only the Vocal Editor. JUCE gives each initialisation value as a list. */
const isPluginWindow = () => startupValue("mode") === "plugin";

function startupValue(name: string): unknown {
  const value = (window.__JUCE__?.initialisationData as Record<string, unknown> | undefined)?.[name];
  return Array.isArray(value) ? value[0] : value;
}

guardComposition(window);

// The language comes with the page (engine/bridge/Bridge.cpp), so the first thing drawn is in it.
const language = startupValue("language");
if (isLanguage(language)) setLanguage(language);
startWithUiSize(startupValue("size"));

createRoot(document.getElementById("root")!).render(<StrictMode>{isPluginWindow() ? <PluginApp /> : <App />}</StrictMode>);
