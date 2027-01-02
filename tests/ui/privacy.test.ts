// Label collects nothing and sends nothing by itself (PRIVACY.md). A new way onto the network has to be
// added to these lists on purpose, and to PRIVACY.md with it. What the built app really connects to is
// checked by tools/package/connections.ps1, for each release.
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");

function filesWith(folder: string, extensions: RegExp, pattern: RegExp): string[] {
  return fs.readdirSync(path.join(repo, folder), { recursive: true, encoding: "utf8" })
    .filter((f) => extensions.test(f) && pattern.test(fs.readFileSync(path.join(repo, folder, f), "utf8")))
    .map((f) => f.replaceAll("\\", "/"))
    .sort();
}

test("the engine reaches the network only for the assistant and for links the user opens", () => {
  const network = /juce::URL\b|WebInputStream|StreamingSocket|DatagramSocket|WinHttp|InternetOpen|URLDownload|curl_easy|NSURLSession \*/;
  assert.deepEqual(filesWith("engine", /\.(cpp|h|mm)$/, network), [
    "ai/Chat.cpp", // is the address on this computer?
    "ai/Provider.cpp", // the provider the user set up
    "bridge/Bridge.cpp", // opens a link in the browser
  ]);
});

test("the interface loads only what Label gives it", () => {
  const network = /\bfetch\s*\(|XMLHttpRequest|new WebSocket|sendBeacon|EventSource/;
  assert.deepEqual(filesWith("ui/src", /\.tsx?$/, network), [
    "arrange/peaks.ts", // the app's own resources
    "testing/testDriver.ts", // debug builds under test, on this computer
    "vocal/view.ts", // the app's own resources
  ]);
  assert.deepEqual(filesWith("ui/src", /\.css$/, /@import\s+(url\()?["']?https?:|url\(\s*["']?(https?:)?\/\//), []);
  assert.doesNotMatch(fs.readFileSync(path.join(repo, "ui/index.html"), "utf8"), /(src|href)=["'](https?:)?\/\//);
});

test("the interface's only packages are React's", () => {
  const { dependencies } = JSON.parse(fs.readFileSync(path.join(repo, "ui/package.json"), "utf8"));
  assert.deepEqual(Object.keys(dependencies).sort(), ["react", "react-dom"]);
});
