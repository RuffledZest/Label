/** How the UI names the operating system's audio defaults ("Windows default", "System default").

    Read from the web view's user agent: Label's UI runs in WebView2 on Windows, WKWebView on
    macOS and WebKitGTK on Linux, and each says which system it is on. */

export type Desktop = "windows" | "mac" | "linux";

export function desktopOf(userAgent: string): Desktop {
  if (/Windows/.test(userAgent)) return "windows";
  if (/Macintosh|Mac OS X/.test(userAgent)) return "mac";
  return "linux";
}

export type SystemWords = {
  /** The output and input that follow the system: "Windows default". */
  defaultDevice: string;
  /** Who switches outputs: "Follows whatever Windows uses". */
  owner: string;
  /** The microphone arming picks: "the Windows default microphone". */
  defaultMicrophone: string;
};

export function systemWords(desktop: Desktop): SystemWords {
  switch (desktop) {
    case "windows":
      return { defaultDevice: "Windows default", owner: "Windows", defaultMicrophone: "the Windows default microphone" };
    case "mac":
      return { defaultDevice: "macOS default", owner: "macOS", defaultMicrophone: "the macOS default microphone" };
    case "linux":
      return { defaultDevice: "System default", owner: "the system", defaultMicrophone: "the system's default microphone" };
  }
}

/** The address where the engine serves files to the page (waveform peaks, the Vocal Editor's
    view). JUCE uses https://juce.backend/ for WebView2 and juce://juce.backend/ for WebKit (macOS
    and Linux), the same rule as its own index.js. Absolute, so it also works with the page on the
    Vite dev server. */
export function backendAddress(desktop: Desktop): string {
  return desktop === "windows" ? "https://juce.backend/" : "juce://juce.backend/";
}

const desktop = desktopOf(typeof navigator === "undefined" ? "" : navigator.userAgent);

/** The words for the system Label is running on. */
export const system: SystemWords = systemWords(desktop);

/** Where the engine serves files on the system Label is running on. */
export const backend = backendAddress(desktop);

/** Friendly names and one-line notes for audio drivers; anything else shows its own name. */
export const DRIVERS: Record<string, { label: string; note: string }> = {
  "Windows Audio": {
    label: "Windows Audio (shared)",
    note: "Plays alongside other apps. The safe default.",
  },
  "Windows Audio (Low Latency Mode)": {
    label: "Windows Audio (shared, low latency)",
    note: "Plays alongside other apps with smaller buffers, where the device supports it.",
  },
  "Windows Audio (Exclusive Mode)": {
    label: "Windows Audio (exclusive)",
    note: "Low latency without an ASIO driver. Other apps go silent while Label uses the device.",
  },
  ASIO: {
    label: "ASIO (audio interfaces)",
    note: "Your interface's own driver: the lowest latency, and all of its inputs and outputs. Other apps may go silent while Label uses it.",
  },
  CoreAudio: {
    label: "Core Audio",
    note: "macOS's own audio system: built-in speakers, headphones and audio interfaces.",
  },
  ALSA: {
    label: "ALSA",
    note: "Linux's audio system. The default device plays through PipeWire or PulseAudio alongside other apps; a \"Direct hardware device\" talks to the interface itself, with all of its outputs, and other apps go silent.",
  },
  JACK: {
    label: "JACK (pro audio)",
    note: "Plays through a running JACK server (or PipeWire's JACK support), with the lowest latency on Linux. Start the server first.",
  },
};
