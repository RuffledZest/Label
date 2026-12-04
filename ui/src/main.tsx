import { StrictMode } from "react";
import { createRoot } from "react-dom/client";
import { App } from "./App";
import { startTestDriver } from "./testing/testDriver";
import "./styles.css";

// Does nothing unless a debug build was started by the end-to-end tests.
startTestDriver();

createRoot(document.getElementById("root")!).render(
  <StrictMode>
    <App />
  </StrictMode>,
);
