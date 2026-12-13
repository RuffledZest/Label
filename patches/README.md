# Dependency patches

Small fixes to submodules, applied automatically by the root `CMakeLists.txt` when you configure. Each one should be as small as possible and go upstream when it can.

| Patch | Why |
| --- | --- |
| `juce/0001-webview2-dropped-file-paths.patch` | JUCE's Windows WebView drops the extra objects WebView2 attaches to page messages, so files dragged in from Explorer reach the page with no disk path. The patch adds their paths to the event payload as `__juce__files`. Used for drag-and-drop audio import. |
| `juce/0002-linux-webview-utf8.patch` | On Linux the web view runs in a separate GTK process that talks to the app over a pipe. Both ends write UTF-8, but the receiving end read the bytes back as if each were one character, and the page's messages were read the same way, so any text that isn't ASCII (Japanese lyrics, accented names, file paths) arrived garbled, twice over on the way in. The patch reads both as UTF-8. Found by the e2e suite's first Linux run (1 Dec 2026). |
| `juce/0003-linux-webkit-runtime-library-names.patch` | On Linux JUCE 8 opens GTK, GLib, WebKitGTK, JavaScriptCore and libsoup by their unversioned names (`libgtk-3.so`), which only the `-dev` packages install. On a normal desktop it found none, so the window stayed white with no message (a friend's Linux Mint test, 5 Dec 2026). The patch uses the runtime names (`libgtk-3.so.0`, `libwebkit2gtk-4.1.so.0`, ...), as JUCE 9 already does: drop it when Label moves to JUCE 9. |
| `tracktion_engine/0001-empty-loop-range-crash.patch` | A new song's play head starts with an empty loop range, and `PlayHead::setLoopRange` turned looping on before storing the real range. For that moment the audio thread could wrap the position around a zero-length loop: an integer divide by zero, which crashed Label (seen once in the e2e run, 30 Nov 2026). The patch stores the range first, and an empty loop leaves the position alone. |
| `tracktion_engine/0002-render-job-cancelled-in-queue.patch` | Tracktion makes some audio in background jobs (a reversed clip's copy of its file, for one). A job cancelled while it still waited in the job pool's queue was deleted without leaving the queue, and a pool thread later ran the deleted job: an intermittent crash of the unit tests on macOS CI (12 and 13 Dec 2026, after "JUCE Assertion failure in juce_ThreadPool.cpp:71"). The patch takes a job that isn't running out of the queue before it can be deleted. Tested by `tests/unit/RenderJobTests.cpp`. Reported upstream as [Tracktion #543](https://github.com/Tracktion/tracktion_engine/issues/543): drop the patch once that is fixed. |

## Updating JUCE or Tracktion

After moving `external/JUCE` (or `external/tracktion_engine`) to a new commit, run `git -C external/JUCE checkout .`, then configure. If a patch no longer applies, CMake stops with the file name. Re-make the change, then regenerate the patch with `git -C external/JUCE diff > patches/juce/<name>.patch` (`patches/tracktion_engine/` for Tracktion).

The submodules show as modified in `git status` because of the applied patches. That's expected (`.gitmodules` sets `ignore = dirty` for both).
