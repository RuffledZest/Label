// The booklet's pictures: how to bring each part of the window up, what to keep of it, and the numbered
// callouts. A callout is placed where its part is when the picture is taken, so it follows a moved button;
// when a part isn't there any more the booklet stops with its name, and its text gets looked at.
import { sleep } from "../../tests/e2e/cdp.mjs";

/** `keep`: the elements the picture shows (else the whole window). `callouts`: [part, name, words], where a part
    is a selector, or [selector, its text]. `at`: where on the part the number goes (0 to 1 across and down). */
export const shots = [
  {
    name: "window", size: [1240, 780],
    async show({ song, label }) {
      await label.key("z", "KeyZ", 90);
      await label.must({ type: "transport.setRange", start: 8 * song.bar, end: 12 * song.bar });
      await label.must({ type: "transport.seek", time: 5 * song.bar });
    },
    callouts: [
      [".transport-controls", "Play, stop, record", "also Loop, the round arrow"],
      [".position", "Position", "bar.beat.sixteenth, and the time in seconds"],
      [".tempo-group", "Tempo", "the song's speed in beats per minute (BPM)"],
      [["button", "Track"], "+ Track", "adds a track: instrument, vocal, audio, folder"],
      [".ruler", "Ruler", "bar numbers. Click to move the playhead; drag along its top for a range", [0.12, 0.2]],
      [".end-marker-flag", "End flag", "where the song stops. Drag it"],
      [".marker-flag", "Marker", "a name for a part of the song"],
      [".track-header", "Track header", "one track's name, mute, solo and volume", [0.02, 0.2]],
      ["[data-clip-id]", "Clip", "a piece of music on a track. Double-click opens it", [0.3, 0.3]],
      [".status-bar", "Status bar", "what the keys do now, your headphones, and how hard Label is working", [0.01, 0.3]],
    ],
  },
  {
    name: "transport", size: [1240, 780], keep: [".transport-bar"],
    callouts: [
      [["button", "File"], "Menus", "File, Edit and Help (?)"],
      [".play-button", "Play or stop", ""],
      [".record-button", "Record", ""],
      [["button", "Count-in"], "Count-in", "a bar of clicks before recording"],
      [["button", "Punch"], "Punch", "records only inside the range"],
      [["button", "Ripple"], "Ripple", "later clips move along when you move or delete one"],
      [["button", "Mixer"], "Mixer", ""],
      [["button", "Assistant"], "Assistant", "ask an AI you connect to compose or mix"],
    ],
  },
  {
    name: "track", size: [1240, 780], keep: [`.track-header[data-kind="vocal"]`],
    within: `document.querySelector('.track-header[data-kind="vocal"]')`,
    callouts: [
      [".track-title", "Name", "double-click to rename; drag the header to move the track", [0.2, 0.5]],
      [".track-voice", "Voice", "on a vocal track: who sings", [0.05, 0.5]],
      [".toggle-mute", "M", "mute: silence this track", [0.5, 1]],
      [".toggle-solo", "S", "solo: hear only this track", [0.5, 1]],
      [".toggle-automation", "Automation", "shows its curves", [0.5, 1]],
      [".track-volume", "Volume", "the same fader as in the mixer", [0.4, 0.9]],
    ],
  },
  {
    name: "pianoroll", size: [1100, 860], keep: [".piano-roll"],
    async show({ song, label }) {
      await label.press(`document.querySelector('[data-clip-id="${await song.clip(song.keys, 0)}"]')`, 2);
      await sleep(900);
    },
    callouts: [
      [".pr-key:nth-child(6)", "Keys", "higher up is a higher note. Click one to hear it", [0.4, 0.5]],
      [".pr-note", "Note", "drag to move, drag its edge for the length", [0, 0]],
      [["button", "Quantize"], "Quantize", "pulls notes onto the grid"],
      [".pr-ruler", "The clip's bars", "click to place the playhead", [0.12, 0.5]],
      [".pr-velocity-track", "Velocity", "how hard each note is played", [0.02, 0.4]],
    ],
  },
  {
    name: "steps", size: [1100, 860], keep: [".piano-roll"],
    async show({ song, label }) {
      await label.press(`document.querySelector('[data-clip-id="${await song.clip(song.drums, 0)}"]')`, 2);
      await sleep(900);
    },
    callouts: [
      [["button", "Steps"], "Steps or Notes", "the step grid, or the piano roll"],
      [["button, select, label", "1/16"], "Step", "how long one step is"],
      [".pr-key:nth-child(3)", "A drum per row", "click the name to hear it; right-click it to fill the row", [0.1, 0.5]],
      [".pr-note", "A hit", "click to add, click again to remove, drag up for louder", [0, 0]],
    ],
  },
  {
    name: "synth", size: [1240, 860], keep: [".effects-panel"],
    async show({ song, label }) {
      await label.closeEditor();
      await label.choose("Bass");
      await label.key("d", "KeyD", 68);
      await sleep(700);
    },
    callouts: [
      [".synth-tabs", "Oscillators", "up to four waves together", [0, 0.2]],
      [".synth-waves", "Wave", "the raw sound", [0, 0]],
      [".synth-envelope", "Envelope", "how a note starts, holds and ends", [0.04, 0.1]],
      [".effects-add", "+ Effect", "after the instrument, on the right"],
    ],
  },
  {
    name: "vocal", size: [1240, 900], keep: [".piano-roll"],
    async show({ song, label }) {
      await label.key("d", "KeyD", 68);
      await label.press(`document.querySelector('[data-clip-id="${song.verse}"]')`, 2);
      await sleep(1500);
    },
    callouts: [
      [["button", "Notes"], "Notes tool", "write and move notes"],
      [["button", "Pitch"], "Pitch pen", "draw how the voice moves between notes"],
      [["button", "Lyrics…"], "Lyrics…", "paste a whole line at once"],
      [".pr-lyric", "A note and its word", "double-click it to type", [0, 0]],
      [".pr-inspector", "Track and Note panel", "Auto pitch, language, vibrato", [0.04, 0.03]],
      [".pr-lane-tabs", "Lanes", "Volume, Gender, Tension, Breath, Sounds", [0.05, 0.1]],
    ],
  },
  {
    name: "takes", size: [1100, 860], keep: [".takes-editor"], takes: true,
    callouts: [
      [["*", "Comp"], "Comp", "what you hear: the best of the takes", [0, 0.2]],
      [`.takes-row[data-take]`, "A take", "drag across a part to use it", [0.35, 0.5]],
      [["button", "Flatten"], "Flatten", "makes the comp ordinary clips"],
    ],
  },
  {
    name: "mixer", size: [1240, 860], keep: [".mixer"],
    async show({ song, label }) {
      await label.closeEditor();
      await label.choose("Lead Vocal");
      await label.key("x", "KeyX", 88);
      await sleep(500);
      await label.must({ type: "transport.seek", time: 9 * song.bar });
      await label.must({ type: "transport.play" });
      await sleep(1500);
    },
    after: ({ label }) => label.must({ type: "transport.stop" }),
    within: `[...document.querySelectorAll(".strip")].find((s) => s.textContent.includes("Lead Vocal"))`,
    callouts: [
      [".strip-trim", "Trim", "the level going into the effects", [0, 0.5]],
      [".inserts", "Effects", "the sound passes them from top to bottom", [0, 0.2]],
      [".sends", "Sends", "a copy to a bus, for a shared reverb", [0, 0.3]],
      [".strip-output", "Output", "where the track plays: Master, or a bus", [0, 0.5]],
      [".knob", "Pan", "left or right", [0.1, 0.5]],
      [".fader", "Fader", "how loud the track is", [0.5, 0.4]],
      [".toggle-mute", "M and S", "mute this one; solo: hear only this one", [0, 0.5]],
    ],
  },
  {
    name: "eq", size: [1240, 860], card: "eq",
    async show({ song, label }) {
      await label.key("x", "KeyX", 88);
      const { id } = await song.effect(song.vocal, "4bandEq");
      await label.must({ type: "plugin.setParams", id, values: [["Low-pass freq", 110], ["Low-pass gain", -14], ["Mid freq 1", 320], ["Mid gain 1", -4], ["Mid Q 1", 1.2], ["High-pass freq", 9000], ["High-pass gain", 4]].map(([param, value]) => ({ param, value })) });
      await label.key("d", "KeyD", 68);
      await sleep(700);
    },
    callouts: [],
  },
  { name: "compressor", size: [1240, 860], card: "compressor", callouts: [] },
  {
    name: "automation", size: [1240, 780], keep: [".automation-lane"], above: 74,
    async show({ song, label }) {
      await label.key("d", "KeyD", 68);
      const key = await song.volumeKey(song.strings);
      await label.must({ type: "automation.show", trackId: song.strings, key, on: true });
      await label.must({ type: "automation.setPoints", key, points: await song.volumePoints(key) });
      await label.key("a", "KeyA", 65);
      await sleep(700);
    },
    callouts: [],
  },
  {
    name: "browser", size: [1240, 780], keep: [".browser"],
    async show({ label }) {
      await label.key("b", "KeyB", 66);
      await sleep(700);
    },
    after: ({ label }) => label.key("b", "KeyB", 66),
    callouts: [
      [".browser-search", "Search", "", [0, 0.2]],
      [".browser-tabs", "Files, Instruments, Effects", "drag one onto the song, or press Enter", [0, 0.2]],
      [".browser-row", "One sound", "choose it to hear it (audio files)", [0, 0.2]],
    ],
  },
  {
    name: "export", size: [1100, 860], keep: ["dialog[open]"],
    async show({ label }) {
      await label.key("e", "KeyE", 69, 2);
      await sleep(700);
    },
    after: ({ label }) => label.key("Escape", "Escape", 27),
    callouts: [],
  },
];
