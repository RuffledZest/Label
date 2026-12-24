// Song templates (arranging step 7b): built-in ones (Song, Vocal only, Instrumental), the user's
// own (File → Save as Template…, kept in Label's Templates folder), New from Template… and the
// empty song's template chips. The test's own templates are deleted at the end.
// Usage: node templates-test.mjs   (app running with the DevTools port)
import { connect, sleep, shot } from "./cdp.mjs";

const app = await connect();
const check = (label, cond, extra = "") => console.log(`${cond ? "PASS" : "FAIL"}  ${label}${extra ? "  " + extra : ""}`);
const state = async () => (await app.send({ type: "project.state" })).state;
const kinds = (s) => s.tracks.map((t) => `${t.kind}:${t.name}`).join(", ");
const NAME = "E2E Template " + Date.now();

// Templates left by an earlier run that stopped part-way are in the user's real Templates folder
// (and menus): they go first.
for (const t of (await app.send({ type: "template.list" })).templates ?? [])
  if (t.id.startsWith("user:E2E Template ")) await app.send({ type: "template.delete", id: t.id });
for (const name of (await app.send({ type: "trackTemplate.list" })).templates ?? [])
  if (name.startsWith("E2E Track ")) await app.send({ type: "trackTemplate.delete", name });

let list = await app.send({ type: "template.list" });
check("the built-in templates are listed first", list.ok && list.templates.slice(0, 4).map((t) => t.id).join() === "song,vocal,instrumental,demo",
  JSON.stringify(list.templates?.map((t) => t.id)));

await app.send({ type: "project.new", discardChanges: true });
let r = await app.send({ type: "project.new", template: "song" });
await sleep(500);
let s = await state();
check("Song: a vocal with keys, bass and pad", r.ok && s.tracks.length === 4 && s.tracks[0].kind === "vocal" && s.tracks.slice(1).every((t) => t.kind === "instrument"), kinds(s));
check("…a new untitled song with nothing to undo", s.untitled && !s.canUndo, JSON.stringify({ untitled: s.untitled, canUndo: s.canUndo }));

r = await app.send({ type: "project.new", template: "vocal", discardChanges: true });
s = await state();
check("Vocal only: one vocal track", r.ok && s.tracks.length === 1 && s.tracks[0].kind === "vocal", kinds(s));
r = await app.send({ type: "project.new", template: "instrumental", discardChanges: true });
s = await state();
check("Instrumental: four instrument tracks", r.ok && s.tracks.length === 4 && s.tracks.every((t) => t.kind === "instrument"), kinds(s));

// The demo song: opened from the start screen, it plays, and there is nothing to undo.
await app.send({ type: "project.new", discardChanges: true });
await sleep(800);
await shot(app, "start");
const demo = JSON.parse(await app.evaluate(`JSON.stringify(document.querySelector(".empty-song-demo")?.getBoundingClientRect() ?? null)`));
check("an empty song offers the demo song", demo !== null);
for (const type of ["mousePressed", "mouseReleased"]) await app.call("Input.dispatchMouseEvent", { type, x: demo.x + demo.width / 2, y: demo.y + demo.height / 2, button: "left", clickCount: 1 });
await sleep(1500);
s = await state();
check("it opens: seven tracks, four markers, its tempo and key", s.tracks.length === 7 && s.markers.length === 4 && s.bpm === 92 && s.key?.scale === "Minor", kinds(s));
check("…with nothing to undo", !s.canUndo);
await app.send({ type: "transport.play" });
await sleep(1500);
await shot(app, "demo");
const levels = JSON.parse(await app.evaluate(`JSON.stringify([...document.querySelectorAll(".track-header")].length)`));
await app.send({ type: "transport.stop" });
check("…and its tracks are on the timeline", levels === 7, String(levels));

// A new song opens at its start, wherever the last one was scrolled to: its first track's button shows.
const place = (js) => app.evaluate(`(() => { const el = document.querySelector(".arrange"); ${js} })()`);
// (Playing from bar 13, so the view follows the playhead there, and still playing when New is chosen.)
await app.send({ type: "transport.seek", time: 32 });
await app.send({ type: "transport.play" });
await sleep(1000);
const along = await place(`return el.scrollLeft;`);
check("playing further on scrolls the demo song along", along > 500, String(along));
await app.send({ type: "project.new", discardChanges: true });
await sleep(800);
check("a new song starts at bar 1", (await place(`return el.scrollLeft;`)) === 0);
await app.send({ type: "track.add", kind: "instrument", preset: "drums" });
await sleep(800);
await shot(app, "after-demo");
check("…and its first track shows Add a MIDI clip", await app.evaluate(`(() => { const r = document.querySelector(".lane-placeholder")?.getBoundingClientRect(); return !!r && r.left > 0 && r.left < innerWidth; })()`));
await app.send({ type: "project.new", template: "instrumental", discardChanges: true });
s = await state();

// The user's own: tempo, a renamed track and a MIDI clip come back in a new song.
await app.send({ type: "tempo.set", index: 0, bpm: 96 });
await app.send({ type: "track.rename", id: s.tracks[0].id, name: "Chords" });
const clip = await app.send({ type: "clip.addMidi", trackId: s.tracks[0].id, start: 0, length: 2 });
await app.send({ type: "clip.setNotes", id: clip.id, notes: [{ pitch: 60, start: 0, length: 1, velocity: 100 }] });
r = await app.send({ type: "template.save", name: NAME });
check("Save as Template saves it", r.ok && r.id === "user:" + NAME, JSON.stringify(r));
s = await state();
check("…and the song stays as it was (untitled, unsaved)", s.untitled && s.dirty);
r = await app.send({ type: "template.save", name: NAME });
check("a name in use asks first (code exists)", !r.ok && r.code === "exists", JSON.stringify(r));
check("…and replaces it when told to", (await app.send({ type: "template.save", name: NAME, overwrite: true })).ok);
check("an empty name is refused", !(await app.send({ type: "template.save", name: "  " })).ok);
list = await app.send({ type: "template.list" });
check("it's listed with the user's templates", list.templates.some((t) => t.id === "user:" + NAME && !t.builtIn));

r = await app.send({ type: "project.new", template: "user:" + NAME });
check("New from it asks about the unsaved song first", !r.ok && r.code === "unsaved");
r = await app.send({ type: "project.new", template: "user:" + NAME, discardChanges: true });
s = await state();
check("New from it: the tempo, the track and its clip are back", r.ok && Math.round(s.bpm) === 96 && s.tracks[0].name === "Chords" && s.tracks[0].clips[0]?.notes.length === 1,
  JSON.stringify({ bpm: s.bpm, first: s.tracks[0]?.name, clips: s.tracks[0]?.clips.length }));
check("…as a new untitled song", s.untitled);

// The dialog and the empty song's chips.
await app.send({ type: "project.new", discardChanges: true });
await sleep(400);
const chips = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".empty-song-templates .chip")].map(b => b.textContent))`).then(JSON.parse);
check("the empty song offers the templates", chips.includes("Song") && chips.includes("Vocal only") && chips.includes(NAME), JSON.stringify(chips));
await app.evaluate(`[...document.querySelectorAll(".empty-song-templates .chip")].find(b => b.textContent === "Vocal only").click(); true`);
await sleep(500);
s = await state();
check("a chip starts the song from that template", s.tracks.length === 1 && s.tracks[0].kind === "vocal", kinds(s));

await app.send({ type: "project.new", discardChanges: true });
await sleep(300);
await app.evaluate(`document.querySelector("nav .menu button").dispatchEvent(new PointerEvent("pointerdown", { button: 0, bubbles: true })); true`);
await sleep(200);
await app.evaluate(`[...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent.includes("New from Template")).click(); true`);
await sleep(500);
const names = await app.evaluate(`JSON.stringify([...document.querySelectorAll(".templates-dialog .template-name")].map(e => e.textContent))`).then(JSON.parse);
check("File → New from Template… lists them all", names.slice(0, 3).join() === "Song,Vocal only,Instrumental" && names.includes(NAME), JSON.stringify(names));
await shot(app, "templates-dialog");
await app.evaluate(`[...document.querySelectorAll(".templates-dialog .template")].find(b => b.textContent.startsWith("Instrumental")).click(); true`);
await sleep(600);
s = await state();
check("choosing one starts the song", s.tracks.length === 4 && !(await app.evaluate(`!!document.querySelector(".templates-dialog")`)), kinds(s));

r = await app.send({ type: "template.delete", id: "user:" + NAME });
list = await app.send({ type: "template.list" });
check("the user's template can be deleted", r.ok && !list.templates.some((t) => t.id === "user:" + NAME));
check("a built-in one can't", !(await app.send({ type: "template.delete", id: "song" })).ok);

// ---- Track templates: one track's sound and mix, added from + Track ------------------------
const TRACK = "E2E Track " + Date.now();
await app.send({ type: "project.new", discardChanges: true });
await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
s = await state();
await app.send({ type: "track.rename", id: s.tracks[0].id, name: "Sub" });
await app.send({ type: "track.setVolume", id: s.tracks[0].id, db: -9 });
const bassClip = await app.send({ type: "clip.addMidi", trackId: s.tracks[0].id, start: 0, length: 2 });
r = await app.send({ type: "trackTemplate.save", id: s.tracks[0].id, name: TRACK });
check("a track saves as a track template", r.ok, JSON.stringify(r));
check("a name in use asks first", (await app.send({ type: "trackTemplate.save", id: s.tracks[0].id, name: TRACK })).code === "exists");
check("a bus can't be one", !(await app.send({ type: "trackTemplate.save", id: (await app.send({ type: "track.add", kind: "bus" })).id, name: TRACK + " bus" })).ok);
await sleep(300);
const plus = await app.evaluate(`(() => { const b = document.querySelector(".add-track"); b.dispatchEvent(new PointerEvent("pointerdown", { button: 0, bubbles: true })); return true; })()`);
await sleep(300);
const offered = await app.evaluate(`[...document.querySelectorAll("[role^=menuitem]")].map(b => b.textContent).filter(t => t.startsWith("Template: "))`);
check("+ Track offers it", plus && offered.includes("Template: " + TRACK), JSON.stringify(offered));
await app.evaluate(`[...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent === ${JSON.stringify("Template: " + TRACK)}).click(); true`);
await sleep(500);
s = await state();
const copy = s.tracks.find((t) => t.name === "Sub" && t.id !== s.tracks[0].id);
check("choosing it adds the track: its name, kind and mix, no clips", !!copy && copy.kind === "instrument" && Math.round(copy.volumeDb) === -9 && copy.clips.length === 0,
  JSON.stringify(s.tracks.map((t) => [t.name, t.kind, t.volumeDb, t.clips.length])));
const menuHas = await app.evaluate(`(() => { const b = document.querySelector(".track-colour"); b.dispatchEvent(new PointerEvent("pointerdown", { button: 0, bubbles: true })); return true; })()`);
await sleep(300);
check("a track's menu has Save as Track Template…", menuHas && (await app.evaluate(`[...document.querySelectorAll("[role^=menuitem]")].some(b => b.textContent === "Save as Track Template…")`)));
await app.evaluate(`document.body.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true })); true`);
// + Track → Track Templates… lists them; Delete… asks, then removes it.
await sleep(300);
await app.evaluate(`(() => { const b = document.querySelector(".add-track"); b.dispatchEvent(new PointerEvent("pointerdown", { button: 0, bubbles: true })); return true; })()`);
await sleep(300);
check("+ Track has Track Templates…", await app.evaluate(`(() => { const m = [...document.querySelectorAll("[role^=menuitem]")].find(b => b.textContent === "Track Templates…"); m?.click(); return !!m; })()`));
await sleep(400);
const listed = await app.evaluate(`[...document.querySelectorAll(".templates-dialog .template-name")].map(e => e.textContent)`);
check("…which lists the user's track templates", listed.includes(TRACK), JSON.stringify(listed));
await shot(app, "track-templates");
await app.evaluate(`document.querySelector(${JSON.stringify(`[aria-label="Delete track template ${TRACK}"]`)}).click(); true`);
await sleep(200);
check("Delete… asks first (nothing gone yet)", (await app.send({ type: "trackTemplate.list" })).templates.includes(TRACK));
await app.evaluate(`[...document.querySelectorAll(".templates-dialog .template-delete")].find(b => b.textContent === "Delete").click(); true`);
check("…and Delete removes it", await (async () => {
  for (let i = 0; i < 30; i++) {
    if (!(await app.send({ type: "trackTemplate.list" })).templates.includes(TRACK)) return true;
    await sleep(100);
  }
  return false;
})());
await sleep(300);
check("…from the dialog's list too", !(await app.evaluate(`[...document.querySelectorAll(".templates-dialog .template-name")].map(e => e.textContent)`)).includes(TRACK));
await app.evaluate(`[...document.querySelectorAll(".dialog-actions button")].find(b => b.textContent === "Close").click(); true`);
void bassClip;

await app.send({ type: "project.new", discardChanges: true });
app.close();
