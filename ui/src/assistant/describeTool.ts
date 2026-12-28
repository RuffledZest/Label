// What the assistant did, in a line a musician reads (the chat panel's activity list). The AI's
// own words come separately; this is the plain record of each change, from the tool and its
// arguments, so nothing it did is hidden behind its summary.

type Args = Record<string, unknown>;

const str = (v: unknown) => (typeof v === "string" ? v : "");
const num = (v: unknown) => (typeof v === "number" && Number.isFinite(v) ? v : null);
const quoted = (v: unknown) => (str(v) ? `“${str(v)}”` : "");

/** "Beat 8" → "bar 3" in 4/4: positions as a musician counts them (1-based bars). */
export function barOf(beat: number, beatsPerBar = 4) {
  const bar = Math.floor(beat / beatsPerBar) + 1;
  const rest = beat - (bar - 1) * beatsPerBar;
  return rest > 1e-6 ? `bar ${bar}, beat ${+(rest + 1).toFixed(2)}` : `bar ${bar}`;
}

const effectNames: Record<string, string> = {
  eq: "EQ", compressor: "Compressor", limiter: "Limiter", reverb: "Reverb", delay: "Delay", filter: "Filter", pitch: "Pitch Shift",
  chorus: "Chorus", phaser: "Phaser", gate: "Gate", deesser: "De-esser", saturation: "Saturation", arpeggiator: "Arpeggiator", chords: "Chords",
};

/** A sound's id as words: "electric-piano" → "electric piano", "kit-lofi" → "lofi kit". */
const soundName = (id: string) => (id.startsWith("kit-") ? `${id.slice(4)} kit` : id.replace(/-/g, " "));

export function describeTool(name: string, args: Args, beatsPerBar = 4): string {
  switch (name) {
    case "get_song": return "Looked at the song";
    case "get_notes": return "Read a clip's notes";
    case "get_effect": return "Looked at an effect";
    case "set_tempo": return num(args.bpm) !== null ? `Set the tempo to ${num(args.bpm)} BPM` : "Set the tempo";
    case "set_time_signature": return `Set the time signature to ${num(args.numerator) ?? "?"}/${num(args.denominator) ?? "?"}`;
    case "add_track": {
      const kind = str(args.kind) === "vocal" ? "vocal track" : str(args.kind) === "bus" ? "bus" : `${soundName(str(args.preset)) || "instrument"} track`;
      const article = /^[aeiou]/i.test(kind) ? "an" : "a";
      return `Added ${article} ${kind}${quoted(args.name) ? " " + quoted(args.name) : ""}`;
    }
    case "set_sound": return `Changed a track's sound to ${soundName(str(args.sound))}`;
    case "rename_track": return `Renamed a track to ${quoted(args.name)}`;
    case "delete_track": return "Deleted a track";
    case "add_folder": {
      const count = Array.isArray(args.track_ids) ? args.track_ids.length : 0;
      return `Added a folder${quoted(args.name) ? " " + quoted(args.name) : ""}${count ? ` holding ${count} track${count === 1 ? "" : "s"}` : ""}`;
    }
    case "move_track":
      return str(args.into_folder_id) ? "Moved a track into a folder" : str(args.before_track_id) ? "Moved a track" : "Moved a track to the end";
    case "unpack_folder": return "Unpacked a folder (its tracks stay)";
    case "set_track_colour": return "Changed a track's colour";
    case "add_midi_clip": {
      const start = num(args.start_beat), length = num(args.length_beats);
      const bars = length !== null ? +(length / beatsPerBar).toFixed(2) : null;
      return `Added a clip${start !== null ? ` at ${barOf(start, beatsPerBar)}` : ""}${bars !== null ? `, ${bars} bar${bars === 1 ? "" : "s"} long` : ""}`;
    }
    case "set_notes": {
      const notes = Array.isArray(args.notes) ? args.notes.length : 0;
      return `Wrote ${notes} note${notes === 1 ? "" : "s"}`;
    }
    case "set_lyrics": return `Set the lyrics ${quoted(args.text)}`;
    case "list_voices": return "Looked at your voices";
    case "set_voice": return `Chose the voice ${quoted(args.voice)}`;
    case "set_language": return `Made a vocal sing in ${str(args.language) === "en" ? "English" : "Japanese"}`;
    case "move_clip": return num(args.start_beat) !== null ? `Moved a clip to ${barOf(num(args.start_beat)!, beatsPerBar)}` : "Moved a clip";
    case "delete_clip": return "Deleted a clip";
    case "set_lane": {
      const lane = str(args.lane);
      const named: Record<string, string> = { cc1: "mod wheel", cc11: "expression", cc64: "sustain pedal", pitchBend: "pitch bend" };
      return `Drew a clip's ${named[lane] ?? (lane.startsWith("cc") ? "CC " + lane.slice(2) : "controller")} lane`;
    }
    case "choose_take": {
      const take = num(args.take);
      const action = str(args.action);
      if (action === "delete") return take !== null ? `Deleted take ${take} of a clip` : "Deleted a take";
      if (action === "keep_only") return "Kept only the playing take of a clip";
      return take !== null ? `Played take ${take} of a clip` : "Chose a take";
    }
    case "set_volume": {
      const db = num(args.db);
      const what = str(args.track_id) === "master" ? "the master volume" : "a track's volume";
      return `Set ${what}${db !== null ? ` to ${db > 0 ? "+" : ""}${db} dB` : ""}`;
    }
    case "set_pan": {
      const pan = num(args.pan);
      if (pan === null) return "Panned a track";
      if (Math.abs(pan) < 0.005) return "Panned a track to the centre";
      return `Panned a track ${Math.round(Math.abs(pan) * 100)}% ${pan < 0 ? "left" : "right"}`;
    }
    case "set_mute": return args.on ? "Muted a track" : "Unmuted a track";
    case "set_solo": return args.on ? "Soloed a track" : "Unsoloed a track";
    case "add_effect": return `Added ${effectNames[str(args.effect)] ?? "an effect"}${str(args.track_id) === "master" ? " to the master" : ""}`;
    case "set_effect_param": return "Adjusted an effect";
    case "remove_effect": return "Removed an effect";
    case "set_output": return str(args.bus_id) === "master" ? "Made a track play into the master" : str(args.bus_id) ? "Made a track play into a bus" : "Made a track play into a new bus";
    case "add_send": return str(args.bus_id) ? "Sent a track to a bus" : "Sent a track to a new bus";
    case "play": return "Started playback";
    case "stop": return "Stopped playback";
    default: return `Used ${name.replace(/_/g, " ")}`;
  }
}

/** Reading tools don't change the song: the activity list leaves them out. */
export const readsOnly = (name: string) => name === "get_song" || name === "get_notes" || name === "get_effect" || name === "list_voices";
