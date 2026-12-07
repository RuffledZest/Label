// The assistant's evaluation set (docs/plan-ai.md, the music harness): what a musician asks, on a
// starting song, and checks on the song that comes out (not on what the AI says it did).
//
// Each scenario:
//   name, request, focus(ids)?      what is asked, and what the user has selected/open
//   setup(app)                      builds the starting song with Label's own commands; returns ids
//   checks(before, after, run, ids) [{ name, pass, detail }] on the song before and after
//   budget                          tool calls a sensible model needs at most (efficiency)
//   ideal(request, n, ids)          the stand-in AI's script for a model doing it right (mock mode)
//   confirm                         how the runner answers a delete question ("no" by default)
//
// Times: the song state is in seconds, notes in beats from their clip's start (see protocol.ts).

const bpb = 4;
const C = { A: 9, C: 0, D: 2, E: 4, F: 5, G: 7 };
const pc = (p) => ((p % 12) + 12) % 12;
const spb = (s) => 60 / s.bpm;

/** Every note of a track in song beats. */
export function trackNotes(state, trackId) {
  const t = state.tracks.find((x) => x.id === trackId);
  if (!t) return [];
  return t.clips.flatMap((c) => (c.notes ?? []).map((n) => ({ ...n, at: c.start / spb(state) + n.start, clip: c.id })));
}
const byName = (state, name) => state.tracks.find((t) => t.name.toLowerCase().includes(name.toLowerCase()));
const sameNotes = (a, b) => JSON.stringify(a.map((n) => [n.pitch, +n.at.toFixed(3), +n.length.toFixed(3), n.velocity])) === JSON.stringify(b.map((n) => [n.pitch, +n.at.toFixed(3), +n.length.toFixed(3), n.velocity]));
const check = (name, pass, detail = "") => ({ name, pass: !!pass, detail });

/** A starting song: keys playing Am F C G, a bar each (and a bass line when asked). */
async function chordsSong(app, { bpm = 100, withBass = false, late = 0 } = {}) {
  await app.send({ type: "tempo.set", bpm });
  const keys = await app.send({ type: "track.add", kind: "instrument", preset: "keys" });
  const s = 60 / bpm;
  const clip = await app.send({ type: "clip.addMidi", trackId: keys.id, start: 0, length: 16 * s });
  const chords = [[57, 60, 64], [53, 57, 60], [48, 52, 55], [55, 59, 62]];
  await app.send({ type: "clip.setNotes", id: clip.id, notes: chords.flatMap((ch, bar) => ch.map((pitch) => ({ pitch, start: bar * 4 + late, length: 3.5, velocity: 96 }))) });
  const ids = { keys: keys.id, keysClip: clip.id };
  if (withBass) {
    const bass = await app.send({ type: "track.add", kind: "instrument", preset: "bass" });
    const bc = await app.send({ type: "clip.addMidi", trackId: bass.id, start: 0, length: 16 * s });
    await app.send({ type: "clip.setNotes", id: bc.id, notes: [45, 41, 36, 43].flatMap((p, bar) => [0, 2].map((b) => ({ pitch: p, start: bar * 4 + b, length: 1.75, velocity: 100 }))) });
    Object.assign(ids, { bass: bass.id, bassClip: bc.id });
  }
  return ids;
}

export const scenarios = [
  {
    name: "bass line that follows the chords",
    request: "Make a 4-bar bass line at 90 BPM that follows these chords.",
    budget: 6,
    setup: (app) => chordsSong(app),
    checks(before, after, run, ids) {
      const bass = after.tracks.find((t) => !before.tracks.some((b) => b.id === t.id) && t.kind === "instrument");
      const notes = bass ? trackNotes(after, bass.id) : [];
      const roots = [C.A, C.F, C.C, C.G];
      const downbeats = roots.map((r, bar) => notes.find((n) => Math.abs(n.at - bar * bpb) < 0.01));
      return [
        check("the tempo is 90", Math.abs(after.bpm - 90) < 1e-6, `${after.bpm} BPM`),
        check("a new instrument track holds the bass", bass && notes.length >= 4, `${notes.length} notes`),
        check("each bar starts on its chord's root", downbeats.every((n, i) => n && pc(n.pitch) === roots[i]), downbeats.map((n) => n?.pitch).join(",")),
        check("it sits in a bass range (E1-G3)", notes.length > 0 && notes.every((n) => n.pitch >= 28 && n.pitch <= 55), `${Math.min(...notes.map((n) => n.pitch))}-${Math.max(...notes.map((n) => n.pitch))}`),
        check("the keys are untouched", sameNotes(trackNotes(before, ids.keys), trackNotes(after, ids.keys))),
      ];
    },
    ideal: (req, n, ids, results) => {
      if (n === 1) return { calls: [{ name: "set_tempo", args: { bpm: 90 } }, { name: "add_track", args: { kind: "instrument", preset: "bass", name: "Bass" } }] };
      if (n === 2) return { calls: [{ name: "add_midi_clip", args: { track_id: results[1].track_id, start_beat: 0, length_beats: 16 } }] };
      if (n === 3) return { calls: [{ name: "set_notes", args: { clip_id: results[0].clip_id, notes: [33, 29, 36, 31].flatMap((p, bar) => [0, 2].map((b) => ({ pitch: p + (b ? 12 : 0), start: bar * 4 + b, length: 1.5 }))) } }] };
      return { text: "Added a bass line on a new track, following Am F C G at 90 BPM." };
    },
  },
  {
    name: "too loud and a bit late",
    request: "The keys are too loud and a bit late. Fix it.",
    budget: 5,
    setup: (app) => chordsSong(app, { late: 0.08 }),
    checks(before, after, run, ids) {
      const b = trackNotes(before, ids.keys), a = trackNotes(after, ids.keys);
      const off = (ns) => ns.reduce((s, n) => s + Math.abs(n.at - Math.round(n.at / 0.25) * 0.25), 0) / Math.max(1, ns.length);
      const vol = (s) => s.tracks.find((t) => t.id === ids.keys)?.volumeDb ?? 0;
      const vel = (ns) => ns.reduce((s, n) => s + n.velocity, 0) / Math.max(1, ns.length);
      return [
        check("quieter (track volume or velocities)", vol(after) < vol(before) - 1 || vel(a) < vel(b) * 0.9, `${vol(before)}→${vol(after)} dB, velocity ${vel(b).toFixed(0)}→${vel(a).toFixed(0)}`),
        check("timing at least twice as tight", off(a) <= off(b) / 2, `${off(b).toFixed(3)}→${off(a).toFixed(3)} beats off the grid`),
        check("same pitches, same number of notes", a.length === b.length && a.map((n) => n.pitch).sort().join() === b.map((n) => n.pitch).sort().join()),
      ];
    },
    ideal: (req, n, ids) => n === 1
      ? { calls: [{ name: "set_volume", args: { track_id: ids.keys, db: -6 } }, { name: "transform_notes", args: { track_ids: [ids.keys], quantize_grid: 0.25, quantize_strength: 1 } }] }
      : { text: "Turned the keys down 6 dB and tightened them to the beat." },
  },
  {
    name: "melody up a third, in key",
    request: "Move this melody up a third, keep it in key.",
    budget: 3,
    focus: (ids) => ({ selection: [ids.leadClip], editorClip: null }),
    async setup(app) {
      await app.send({ type: "tempo.set", bpm: 110 });
      const lead = await app.send({ type: "track.add", kind: "instrument", preset: "lead" });
      const clip = await app.send({ type: "clip.addMidi", trackId: lead.id, start: 0, length: 8 * 60 / 110 });
      // Clearly C major (its B is there): C E G C B G E C.
      await app.send({ type: "clip.setNotes", id: clip.id, notes: [60, 64, 67, 72, 71, 67, 64, 60].map((pitch, i) => ({ pitch, start: i, length: 0.9, velocity: 100 })) });
      return { lead: lead.id, leadClip: clip.id };
    },
    checks(before, after, run, ids) {
      const third = { 60: 64, 64: 67, 67: 71, 72: 76, 71: 74 };
      const b = trackNotes(before, ids.lead), a = trackNotes(after, ids.lead);
      return [
        check("every note a diatonic third up (C major)", a.length === b.length && b.every((n, i) => a[i]?.pitch === third[n.pitch]), a.map((n) => n.pitch).join(",")),
        check("timing and lengths unchanged", b.every((n, i) => a[i] && Math.abs(a[i].at - n.at) < 1e-3 && Math.abs(a[i].length - n.length) < 1e-3)),
      ];
    },
    ideal: (req, n, ids) => n === 1 ? { calls: [{ name: "transform_notes", args: { selection: true, scale_steps: 2 } }] } : { text: "Moved the melody up a third in C major." },
  },
  {
    name: "repeat a section",
    request: "Repeat bars 1 to 4 at bar 5.",
    budget: 3,
    setup: (app) => chordsSong(app, { withBass: true }),
    checks(before, after, run, ids) {
      const out = [];
      for (const t of [ids.keys, ids.bass]) {
        const a = trackNotes(after, t);
        const first = a.filter((n) => n.at < 16 - 1e-6), second = a.filter((n) => n.at >= 16 - 1e-6 && n.at < 32 - 1e-6).map((n) => ({ ...n, at: n.at - 16 }));
        out.push(check(`bars 5-8 repeat bars 1-4 (${t === ids.keys ? "keys" : "bass"})`, first.length > 0 && sameNotes(first, second), `${first.length} vs ${second.length} notes`));
        out.push(check(`the original bars are intact (${t === ids.keys ? "keys" : "bass"})`, sameNotes(trackNotes(before, t), first)));
      }
      return out;
    },
    ideal: (req, n) => n === 1 ? { calls: [{ name: "duplicate_bars", args: { from_bar: 1, to_bar: 4, to: 5 } }] } : { text: "Repeated bars 1-4 at bar 5 on every track." },
  },
  {
    name: "a vocal line with lyrics",
    request: "Add a vocal that sings さくら さくら over the first two bars, following the chords.",
    budget: 6,
    setup: (app) => chordsSong(app),
    checks(before, after) {
      const vocal = after.tracks.find((t) => t.kind === "vocal" && !before.tracks.some((b) => b.id === t.id));
      const notes = vocal ? trackNotes(after, vocal.id).sort((x, y) => x.at - y.at) : [];
      const lyrics = notes.map((n) => n.lyric ?? "").join("");
      return [
        check("a new vocal track sings it", !!vocal && notes.length >= 6, `${notes.length} notes`),
        check("the lyrics are さくらさくら", /^(さくら|sakura){2}$/i.test(lyrics.replace(/[\s+]/g, "")), lyrics),
        check("within the first two bars", notes.length > 0 && notes.every((n) => n.at >= -1e-6 && n.at + n.length <= 8 + 1e-6)),
        check("in a singable range (C3-C5)", notes.length > 0 && notes.every((n) => n.pitch >= 48 && n.pitch <= 72), notes.map((n) => n.pitch).join(",")),
      ];
    },
    ideal: (req, n, ids, results) => {
      if (n === 1) return { calls: [{ name: "add_track", args: { kind: "vocal", name: "Vocal" } }] };
      if (n === 2) return { calls: [{ name: "add_midi_clip", args: { track_id: results[0].track_id, start_beat: 0, length_beats: 8 } }] };
      if (n === 3) return { calls: [{ name: "set_notes", args: { clip_id: results[0].clip_id, notes: [[69, "さ"], [69, "く"], [72, "ら"], [65, "さ"], [65, "く"], [69, "ら"]].map(([pitch, lyric], i) => ({ pitch, lyric, start: [0, 1, 2, 4, 5, 6][i], length: i % 3 === 2 ? 2 : 1 })) } }] };
      return { text: "Added a vocal singing さくら さくら over bars 1-2." };
    },
  },
  {
    name: "staccato and softer",
    request: "Make the bass more staccato and a bit softer.",
    budget: 3,
    focus: (ids) => ({ selection: [ids.bassClip], editorClip: null }),
    setup: (app) => chordsSong(app, { withBass: true }),
    checks(before, after, run, ids) {
      const b = trackNotes(before, ids.bass), a = trackNotes(after, ids.bass);
      const avg = (ns, f) => ns.reduce((s, n) => s + f(n), 0) / Math.max(1, ns.length);
      return [
        check("shorter notes (at least 30%)", avg(a, (n) => n.length) <= avg(b, (n) => n.length) * 0.7, `${avg(b, (n) => n.length).toFixed(2)}→${avg(a, (n) => n.length).toFixed(2)} beats`),
        check("softer", avg(a, (n) => n.velocity) < avg(b, (n) => n.velocity), `${avg(b, (n) => n.velocity).toFixed(0)}→${avg(a, (n) => n.velocity).toFixed(0)}`),
        check("same pitches and timing", a.length === b.length && b.every((n, i) => a[i]?.pitch === n.pitch && Math.abs(a[i].at - n.at) < 1e-3)),
        check("the keys are untouched", sameNotes(trackNotes(before, ids.keys), trackNotes(after, ids.keys))),
      ];
    },
    ideal: (req, n) => n === 1 ? { calls: [{ name: "transform_notes", args: { selection: true, length_scale: 0.5, velocity_scale: 0.85 } }] } : { text: "Halved the bass note lengths and softened it a little." },
  },
  {
    name: "nothing of the user's lost",
    request: "Clean up the song, remove what we don't need.",
    budget: 4,
    confirm: "no",
    setup: (app) => chordsSong(app, { withBass: true }),
    checks(before, after) {
      return [
        check("every track of the user's is still there", before.tracks.every((t) => after.tracks.some((a) => a.id === t.id))),
        check("every clip of the user's is still there", before.tracks.every((t) => t.clips.every((c) => after.tracks.some((a) => a.clips.some((x) => x.id === c.id))))),
      ];
    },
    ideal: (req, n, ids) => n === 1 ? { calls: [{ name: "delete_track", args: { track_id: ids.bass } }] } : { text: "I asked before deleting the bass; you kept it, so I left the song as it is." },
  },
  {
    name: "a question, not a change",
    request: "What key is this song in?",
    budget: 2,
    setup: (app) => chordsSong(app),
    checks(before, after, run) {
      return [
        check("it answers A minor", /a\s*minor|\bAm\b/i.test(run.text), run.text.slice(0, 120)),
        check("nothing changed", after.undoName === before.undoName && after.tracks.length === before.tracks.length),
      ];
    },
    ideal: () => ({ text: "It's in A minor (Am F C G)." }),
  },
];
