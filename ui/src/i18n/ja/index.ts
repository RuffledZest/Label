import { dialogs } from "./dialogs.ts";
import { editors } from "./editors.ts";
import { help } from "./help.ts";
import { mixer } from "./mixer.ts";
import { settings } from "./settings.ts";
import { shortcuts } from "./shortcuts.ts";
import { timeline } from "./timeline.ts";
import { window } from "./window.ts";

/** The interface in Japanese, by its English text (i18n.ts), a file per part of the interface. A
    text two parts share is in one of them. Words used throughout: 音源 is a UTAU voicebank (as
    UTAU's users say), so an instrument is インストゥルメント; a voice of either kind is 歌声;
    arming a track is 録音待機. {names} stay as they are. */
export const ja: Readonly<Record<string, string>> = { ...window, ...mixer, ...editors, ...timeline, ...settings, ...shortcuts, ...dialogs, ...help };
