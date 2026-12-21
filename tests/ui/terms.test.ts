// A voice's terms (ui/src/vocal/terms.ts): when the first-use reminder shows, its words, and the
// dialog's tabs. Run: node --test tests/ui
import { test } from "node:test";
import assert from "node:assert/strict";
import { needsReminder, onVoiceTermsRequest, reminderText, requestVoiceTerms, termsTabs } from "../../ui/src/vocal/terms.ts";

const doc = (name: string) => ({ name, path: `C:/Voices/Rei/${name}` });
const vocoder = (nonCommercial: boolean) => ({
  name: "tgm_hifigan", installed: true, folder: "C:/Voices/Rei/dsvocoder", bundled: true,
  documents: [doc("LICENSE.txt")], nonCommercial, nonCommercialLine: nonCommercial ? "CC-BY-NC 4.0" : "",
});

test("the reminder shows for unread terms, and for a non-commercial vocoder even with no terms file", () => {
  assert.equal(needsReminder({ read: false, documents: [doc("readme.txt")], vocoder: null }), true);
  assert.equal(needsReminder({ read: true, documents: [doc("readme.txt")], vocoder: vocoder(true) }), false);
  assert.equal(needsReminder({ read: false, documents: [], vocoder: null }), false);
  assert.equal(needsReminder({ read: false, documents: [], vocoder: vocoder(false) }), false);
  assert.equal(needsReminder({ read: false, documents: [], vocoder: vocoder(true) }), true);
});

test("the reminder's words: the terms, and a warning only for a non-commercial vocoder", () => {
  assert.deepEqual(reminderText({ name: "Rei", documents: [doc("readme.txt")], vocoder: null }),
    { lead: "has terms of use: read them before you share music made with it.", warning: null });
  assert.match(reminderText({ name: "Rei", documents: [doc("readme.txt")], vocoder: vocoder(true) }).warning ?? "", /limits commercial use/);
  assert.equal(reminderText({ name: "Rei", documents: [], vocoder: vocoder(true) }).lead, "has no terms file of its own.");
});

test("the dialog's tabs: the voice's files, then its vocoder's", () => {
  const tabs = termsTabs({ documents: [doc("terms.txt"), doc("readme.txt")], vocoder: vocoder(true) });
  assert.deepEqual(tabs.map((t) => `${t.group}:${t.name}`), ["voice:terms.txt", "voice:readme.txt", "vocoder:LICENSE.txt"]);
  assert.deepEqual(termsTabs({ documents: [], vocoder: null }), []);
});

test("a request to open a voice's terms reaches every listener until it stops listening", () => {
  const first: string[] = [];
  const second: string[] = [];
  const stopFirst = onVoiceTermsRequest((path) => first.push(path));
  const stopSecond = onVoiceTermsRequest((path) => second.push(path));
  requestVoiceTerms("C:/Voices/Rei");
  stopFirst();
  requestVoiceTerms("C:/Voices/Kai");
  stopSecond();
  requestVoiceTerms("C:/Voices/Mio"); // nobody listening: nothing happens
  assert.deepEqual(first, ["C:/Voices/Rei"]);
  assert.deepEqual(second, ["C:/Voices/Rei", "C:/Voices/Kai"]);
});

test("the end-to-end tests' way in opens the same request", () => {
  const opened: string[] = [];
  const stop = onVoiceTermsRequest((path) => opened.push(path));
  (globalThis as { __labelOpenVoiceTerms?: (path: string) => void }).__labelOpenVoiceTerms?.("/home/me/voices/Rei");
  stop();
  assert.deepEqual(opened, ["/home/me/voices/Rei"]);
});
