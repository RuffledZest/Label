/** Whether a key press belongs to an input method choosing characters (Japanese, Chinese, Korean):
    Enter accepts a conversion and Escape undoes it there. WebKit (macOS) reports the Enter that
    ends one after it has ended, with only the key code 229 to tell it by. */
export const isComposing = (e: { isComposing?: boolean; keyCode?: number }) => !!e.isComposing || e.keyCode === 229;

/** Keeps those key presses from every handler of ours, so Enter doesn't save a lyric half chosen
    nor Escape throw it away. The input method and the text box still get them. */
export function guardComposition(target: Window) {
  target.addEventListener("keydown", (e) => {
    if (isComposing(e)) e.stopImmediatePropagation();
  }, true);
}
