# Dependency patches

Small fixes to submodules, applied automatically by the root `CMakeLists.txt` when you configure. Each one should be as small as possible and go upstream when it can.

| Patch | Why |
| --- | --- |
| `juce/0001-webview2-dropped-file-paths.patch` | JUCE's Windows WebView drops the extra objects WebView2 attaches to page messages, so files dragged in from Explorer reach the page with no disk path. The patch adds their paths to the event payload as `__juce__files`. Used for drag-and-drop audio import. |

## Updating JUCE

After moving `external/JUCE` to a new commit, run `git -C external/JUCE checkout .`, then configure. If a patch no longer applies, CMake stops with the file name. Re-make the change, then regenerate the patch with `git -C external/JUCE diff > patches/juce/<name>.patch`.

The submodule shows as modified in `git status` because of the applied patches. That's expected (`.gitmodules` sets `ignore = dirty` for it).
