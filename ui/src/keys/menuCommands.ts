import type { Actions } from "../state/actions";

/** What the File, Edit and Help menus have that isn't a keyboard command: the command finder lists these too
    (tests/ui/commandSearch.test.ts checks that no menu entry is missing from it). */
export const MENU_COMMANDS = [
  { action: "newFromTemplate", label: "New from Template…" },
  { action: "openZip", label: "Open Song from ZIP…" },
  { action: "saveAsTemplate", label: "Save as Template…" },
  { action: "exportZip", label: "Export Song as ZIP…" },
  { action: "exportMidi", label: "Export MIDI…" },
  { action: "exportDawProject", label: "Export DAWproject…" },
  { action: "versions", label: "Earlier Versions…" },
  { action: "unusedAudio", label: "Remove Unused Audio…" },
  { action: "songNotes", label: "Song Notes…" },
  { action: "whatCauses", label: "What's Causing This?…" },
  { action: "credits", label: "Song Credits…" },
  { action: "plugins", label: "Plugins…" },
  { action: "midiPanic", label: "MIDI Panic (All Notes Off)" },
  { action: "guide", label: "User Guide" },
  { action: "reportProblem", label: "Report a Problem…" },
  { action: "joinDiscord", label: "Join the Discord" },
  { action: "about", label: "About Label" },
] as const satisfies readonly { action: keyof Actions; label: string }[];
