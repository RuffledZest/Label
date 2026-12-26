# Release 1.0: plan (8 Dec 2026)

The first stage after M7 (owner, 8 Dec): people download Label and install it, instead of building it
from source. Windows first; the Linux AppImage rides along; macOS when the Mac work gets there.

## What's there today

- `cmake --build --preset windows-release` builds a Release Label.exe and its helpers, but nothing
  packages them, the version is `0.0.1` (`product.json`), and the app links Microsoft's C++ runtime
  dynamically, so a PC without the "Visual C++ Redistributable" can't start it.
- Linux: `tools/package/linux-appimage.sh` makes an AppImage (tested on a clean Ubuntu in WSL and on
  a Linux Mint desktop).
- CI (`.github/workflows/ci.yml`) runs only by hand while the repo is private.

## Steps

1. **A Windows installer.** Per-user by default (no admin prompt): Label, its three helpers
   (plugin host, voice host, LabelMCP), ONNX Runtime, LAME and every licence file into
   `%LOCALAPPDATA%\Programs\Label`; Start menu entry; an uninstaller
   that leaves the user's songs, settings and voices alone. It checks for WebView2 (built into
   Windows 11) and the C++ runtime, and offers them if missing (or the runtime gets linked in
   statically: decided while building, whichever is simpler and smaller).
   Not in 1.0: double-clicking a song. A `.label` song is a folder, and Windows can't give a kind
   of folder its own app; songs open from File → Open, a drop on the window, or Label's command
   line.
   Optional: the Label Vocal plugin (VST3 and CLAP into the system plugin folders; that part needs
   admin).
2. **Release builds and their checks.** The release preset builds everything the installer needs;
   the unit tests and a smoke e2e run against the Release build (not only Debug). A fresh Windows
   (a VM or Windows Sandbox) installs it, opens a song, plays, exports, uninstalls cleanly.
3. **Version and notes.** `product.json` gets the release version; `CHANGELOG.md` says what's in it,
   in plain words; About shows the version.
4. **The privacy page** (`PRIVACY.md`, linked from About and the README): Label sends nothing
   anywhere by itself; WebView2's own data (SmartScreen, crash dumps, per Windows' settings);
   ONNX Runtime with telemetry switched off; the AI assistant only talks to the provider and key the
   user chose; crash reports stay on the PC.
5. **Publishing.** A GitHub Release with the installer, the AppImage, checksums (SHA-256) and the
   notes. Once the repo is public, CI turns on for pushes and PRs (free for public repos) and can
   build the release itself, so it's reproducible, not "whatever was on the owner's PC".

## Progress

- **8 Dec 2026, branch pc/release-1: the installer works.** `tools/package/windows-installer.ps1`
  builds Release, stages Label and its helpers, Microsoft's C++ runtime (app-local), the licences
  and docs, and the plugin; checks that each staged file is there and that every program and library
  finds its DLLs (dumpbin); then Inno Setup (`tools/package/windows/Label.iss`) makes
  `build/package/Label-0.9.0-Windows-Setup.exe` (58 MB) and its `.sha256`.
  Checked on the owner's PC: a silent per-user install puts Label in `%LOCALAPPDATA%\Programs\Label`,
  the plugin in the per-user VST3/CLAP folders, a Start menu entry and an uninstall entry ("Label
  0.9.0 by RuffledZest"); the installed Label opens a song, sings it and exports WAV and MP3 (the
  bundled LAME loads); uninstalling removes all of it and keeps `%LOCALAPPDATA%\Label`.
  Also: version 0.9.0; File → About (version, privacy summary, links that open only the project's
  own pages: `engine/bridge/Links.h`); `PRIVACY.md`; `CHANGELOG.md`; a placeholder icon for the app
  and installer (the AppImage's); the README's Install section.
  **Not checked yet:** a clean Windows without Visual Studio (this PC has the C++ runtime and
  WebView2 already; Windows Sandbox isn't available on Windows Home). The dumpbin check covers the
  DLLs; the first real test is another PC or a VM.
- **9 Dec 2026: the Release build checked.** The Release unit tests: 218 cases, all pass (1
  skipped by design). The installer, silent per-user, then 8 e2e suites against the *installed*
  Label (`run-all.mjs <installed Label.exe> --no-mic --only engine-test,ui-test,vocal-test,
  export-test,m3-song-test,diffsinger-voice-test,ux-test,crash-test`): 131/131; uninstalling left
  nothing behind and kept `%LOCALAPPDATA%\Label`. The runner needed one fix for that: an installed
  Label has no unit-test program beside it to write the test voicebank, so it uses the build's.
- **11 Dec 2026: rebuilt from main with Vocal Pro steps 1-5** (still 0.9.0: nothing was published).
  The Release unit tests: 247 cases, all pass. The installer (56.7 MB), silent per-user, then the
  same 8 e2e suites against the installed Label: 131/131; uninstalling left nothing behind and kept
  `%LOCALAPPDATA%\Label`. `CHANGELOG.md` lists the Vocal Pro work. The Linux AppImage at 0.9.0
  (42 MB, linux-release in WSL Ubuntu 24.04): on the clean distro (LabelClean, no -dev packages)
  every library is found and it reaches "window loaded". A scan of every commit found no
  keys or tokens, no voicebanks or models (one test fixture), and nothing over 1 MB but the CMU
  dictionary.
- **11 Dec 2026: what a clean Windows would miss, checked on this PC** (no Windows Sandbox or
  Hyper-V on Windows Home; uninstalling Visual Studio wouldn't remove the C++ runtime other apps
  installed). While the 8 e2e suites ran against the installed Label (131/131), every DLL it
  loaded was recorded: the C++ runtime came from Label's own folder, the rest from Windows, the
  graphics drivers and WebView2 (part of Windows 11). Every staged program's imports are either
  staged or Windows' own. The installer script now refuses a program that would take a DLL from
  Visual Studio's runtime in System32 instead of its own folder (the old check counted any
  System32 file as found; tried by removing a helper's runtime DLLs: all three named).
- **26 Dec 2026: GitHub builds the release** (`.github/workflows/release.yml`). To release: put the version
  in `product.json`, move the entries under "Next release" in `CHANGELOG.md` to a section for it, merge, then
  push a tag `v<version>`. It builds the installer and the AppImage, runs the unit tests on the Release build,
  installs, starts and uninstalls Label there (`tools/package/try-installer.ps1`), starts the AppImage, and
  puts both in a draft release with the notes. Nothing is public until **Publish** is pressed on GitHub. The
  draft also has the maps that `tools/package/crash-lookup.mjs` reads that release's crash notes with.
- **Left:** a real second PC is still the last word (Windows 10, other locales, other GPUs), and publishing (a
  GitHub Release once the repo is public; CI turned on then, and it builds the release).

## Decided (owner, 8 Dec 2026: "go with your recommendations")

- **Inno Setup**, per-user install (no admin). The Label Vocal plugin, when chosen, goes to the
  per-user plugin folders the VST3 and CLAP specs define (`%LOCALAPPDATA%\Programs\Common\VST3`
  and `...\CLAP`), so that needs no admin either.
- **Unsigned** for now; the README says what Windows shows and how to get past it.
- **Version 0.9.0** (Claude's pick: "nearly 1.0", an early release; one line in `product.json`).
- **Built on this PC** until the repo is public, then in GitHub Actions.
- **No update checks.**
- Microsoft's C++ runtime ships next to Label.exe (app-local, as Microsoft allows): ONNX Runtime
  needs it anyway, so linking Label statically wouldn't remove it.

## What the owner was asked

1. **Installer tool.** Recommended: **Inno Setup** (free, used by many audio apps, a per-user
   install needs no admin; it's only a build tool, nothing of it ships). Alternatives: WiX/MSI
   (heavier, for company IT), MSIX (sandboxed: awkward for plugins and voice folders).
2. **Code signing.** Unsigned, Windows SmartScreen shows "Windows protected your PC" until enough
   people have run it, and users click "More info → Run anyway". Signing costs money each year
   (a certificate, or Microsoft's signing service where it's available to individuals). Recommended
   for an early release: unsigned, with the README saying what to expect; revisit when there are
   users.
3. **The version number.** `1.0.0`, or `0.9.0` / `1.0.0-beta` to match "early release".
4. **Where the release is built.** Recommended: GitHub Actions once the repo is public (free,
   repeatable); until then on this PC.
5. **Update checks.** Recommended: none in 1.0 (nothing phones home); the README and the GitHub
   Release are how people hear about updates. A "check for updates" button that only runs when
   clicked could come later.
