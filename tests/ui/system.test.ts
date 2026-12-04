// How the UI names the system's audio defaults (ui/src/settings/system.ts). Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { desktopOf, systemWords, backendAddress, DRIVERS } from "../../ui/src/settings/system.ts";

// The user agents of the three web views Label's UI runs in.
const webView2 =
  "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/142.0.0.0 Safari/537.36 Edg/142.0.0.0";
const wkWebView = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko)";
const webKitGtk = "Mozilla/5.0 (X11; Ubuntu; Linux x86_64) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.0 Safari/605.1.15";

test("each web view says which system it is on", () => {
  assert.equal(desktopOf(webView2), "windows");
  assert.equal(desktopOf(wkWebView), "mac");
  assert.equal(desktopOf(webKitGtk), "linux");
  assert.equal(desktopOf(""), "linux", "an unknown web view gets the neutral words");
});

test("only Windows is called Windows", () => {
  assert.equal(systemWords("windows").defaultDevice, "Windows default");
  assert.equal(systemWords("mac").defaultDevice, "macOS default");
  for (const desktop of ["mac", "linux"] as const) {
    const words = Object.values(systemWords(desktop)).join(" ");
    assert.doesNotMatch(words, /Windows/, desktop);
  }
  assert.equal(`Follows whatever ${systemWords("linux").owner} uses`, "Follows whatever the system uses");
});

test("every platform's drivers have a friendly name and a note", () => {
  // Driver names as JUCE reports them on Windows, macOS and Linux.
  for (const driver of ["Windows Audio", "Windows Audio (Exclusive Mode)", "Windows Audio (Low Latency Mode)", "ASIO", "CoreAudio", "ALSA", "JACK"]) {
    assert.ok(DRIVERS[driver]?.label, driver);
    assert.ok(DRIVERS[driver]?.note, driver);
  }
});

test("the engine's files are fetched from the address each web view serves them at", () => {
  // JUCE: WebView2 serves https://juce.backend/, WebKit (macOS, Linux) juce://juce.backend/.
  assert.equal(backendAddress("windows"), "https://juce.backend/");
  assert.equal(backendAddress("mac"), "juce://juce.backend/");
  assert.equal(backendAddress("linux"), "juce://juce.backend/");
});
