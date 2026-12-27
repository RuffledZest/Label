import { t } from "../i18n/i18n";

export type Topic = "load" | "notes" | "steps" | "vocal" | "takes" | "mixer" | "effects" | "browser";
export type Brief = {
  title: string;
  /** What the panel is, in a sentence or two. */
  what: string;
  /** What to know or try: a control's name as the panel shows it, and what it does. */
  parts: [name: string, what: string][];
  /** Where the guide says more: a page and one of its headings (tests/ui/topics.test.ts looks them up). */
  page: string;
  slug: string;
};

export const TOPICS: Topic[] = ["load", "notes", "steps", "vocal", "takes", "mixer", "effects", "browser"];

/** What a panel's "?" says. */
export function briefOf(topic: Topic): Brief {
  switch (topic) {
    case "load":
      return {
        title: t("Audio load"),
        what: t("How much of its time Label needs to make the sound. Up to about 70% is fine. Near 100% it can't keep up, and you hear clicks and gaps."),
        parts: [
          [t("Freeze a track"), t("Right-click its header. It plays a finished recording of itself, which costs almost nothing, until you unfreeze it.")],
          [t("A larger buffer"), t("In Audio Settings. Label gets more time for each piece of sound; what you play live is heard a little later.")],
          [t("The list"), t("The heaviest instruments and effects are at the top. Click one to go to its track.")],
        ],
        page: "mixing", slug: "when-the-sound-breaks-up",
      };
    case "notes":
      return {
        title: t("Writing notes"),
        what: t("Up is higher, right is later. Click to write a note, drag it to move it, drag its edge to make it longer."),
        parts: [
          [t("Key and scale"), t("The notes that belong together in your song, C major say. Rows outside them are dark. It only guides you: you can still write anywhere.")],
          [t("Keep in key"), t("On, a click on a dark row lands on the nearest row that is in the key, and moved notes skip the dark ones.")],
          [t("Chord"), t("One click writes several notes that sound good together. Triad in key picks the ones that fit your song.")],
          [t("Other notes"), t("Shows faintly what your other tracks play at the same time, to write along with.")],
          [t("Quantize"), t("Moves notes onto the grid, so a part played by hand is in time.")],
        ],
        page: "arranging", slug: "writing-notes-to-fit-the-song",
      };
    case "steps":
      return {
        title: t("Drum steps"),
        what: t("Each row is a drum, each square a moment in the bar. Click a square to put a hit there, and again to take it away."),
        parts: [
          [t("A first beat"), t("With a step of 1/16: the kick on squares 1 and 9, the snare on 5 and 13, the closed hat on every other square.")],
          [t("Loudness"), t("Drag a hit up or down. A few quieter hits make a beat sound less like a machine.")],
          [t("Step"), t("How long a square is. A smaller one gives fast hat rolls.")],
        ],
        page: "drums", slug: "put-in-a-beat",
      };
    case "vocal":
      return {
        title: t("The Vocal Editor"),
        what: t("Each note is a syllable the voice sings: how high it is, and how long. Double-click a note to type its word."),
        parts: [
          [t("Lyrics…"), t("Type a whole line; its syllables are laid on the notes in order.")],
          [t("Pitch"), t("Draw how the voice slides between notes. Alt-drag gives a part back to the voice.")],
          [t("The lanes below"), t("Loudness, breath, tension and more, drawn over time. Leave them and the voice sings as it was made.")],
          [t("Striped notes"), t("The voice is still being prepared there. In red: it couldn't sing that.")],
        ],
        page: "vocal-editor", slug: "notes-and-lyrics",
      };
    case "takes":
      return {
        title: t("Takes"),
        what: t("Several tries at the same part, one under another. The comp on top is what you hear, put together from the best bits of each."),
        parts: [
          [t("Make takes"), t("Drag a range along the top of the ruler (2 seconds or longer), turn on Loop and record. Each time round is a take.")],
          [t("Choose"), t("Drag across the part of a take you like. Click a take's name to use all of it.")],
          [t("Flatten"), t("When you're happy: the comp becomes ordinary clips.")],
        ],
        page: "recording", slug: "audio-takes-and-comping",
      };
    case "mixer":
      return {
        title: t("The mixer"),
        what: t("One strip for each track, and Master at the right, which everything goes through. A strip's sound passes from top to bottom."),
        parts: [
          [t("Fader"), t("How loud the track is. Start with every one a little down, and bring up what matters most.")],
          [t("Pan"), t("Left or right. Spread guitars and keys; keep the kick, bass and main voice in the middle.")],
          [t("Effects"), t("They change this track only: an EQ to clear space, a compressor to even out the loudness.")],
          [t("Sends"), t("Copies of the track sent to a bus, so many tracks can share one reverb.")],
          [t("Meter"), t("If Master reaches red, turn things down: the sound is cut off there.")],
        ],
        page: "mixing", slug: "a-channel-strips-basics",
      };
    case "effects":
      return {
        title: t("Effects, side by side"),
        what: t("The sound passes through these from left to right, so their order matters."),
        parts: [
          [t("EQ"), t("Turns the low, middle or high part of a sound up or down.")],
          [t("Compressor"), t("Turns the loud moments down, so the whole can be louder and steadier.")],
          [t("Reverb and Delay"), t("A room around the sound, and echoes of it. A little goes a long way.")],
          [t("A good order"), t("EQ, then Compressor, then Reverb or Delay last.")],
        ],
        page: "mixing", slug: "effects",
      };
    case "browser":
      return {
        title: t("The browser"),
        what: t("Everything you can add to the song: your sound files, instruments and effects."),
        parts: [
          [t("Listen first"), t("Click a sound file to hear it before you use it.")],
          [t("Add"), t("Double-click, or drag it to a track or to an empty place below them.")],
          [t("Search"), t("Type part of a name.")],
        ],
        page: "browser", slug: "add-to-the-song",
      };
  }
}
