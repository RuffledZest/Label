# Release 1.0: plan (8 Dec 2026)

The first stage after M7 (owner, 8 Dec): people download Label and install it, instead of building it
from source. Windows first; the Linux AppImage rides along; macOS when the friend's work gets there.

## What's there today

- `cmake --build --preset windows-release` builds a Release Label.exe and its helpers, but nothing
  packages them, the version is `0.0.1` (`product.json`), and the app links Microsoft's C++ runtime
  dynamically, so a PC without the "Visual C++ Redistributable" can't start it.
- Linux: `tools/package/linux-appimage.sh` makes an AppImage (tested on a clean Ubuntu in WSL and on
  the friend's Mint).
- CI (`.github/workflows/ci.yml`) runs only by hand while the repo is private.

## Steps

1. **A Windows installer.** Per-user by default (no admin prompt): Label, its three helpers
   (plugin host, voice host, LabelMCP), ONNX Runtime, LAME and every licence file into
   `%LOCALAPPDATA%\Programs\Label`; Start menu entry; `.label` songs open with Label; an uninstaller
   that leaves the user's songs, settings and voices alone. It checks for WebView2 (built into
   Windows 11) and the C++ runtime, and offers them if missing (or the runtime gets linked in
   statically: decided while building, whichever is simpler and smaller).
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

## What the owner decides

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
