# Contributing to Label

Thanks for looking! Label is an early release maintained by one person ([RuffledZest](https://github.com/RuffledZest)),
mostly in spare time, so replies can take a while. Bug reports, tests on other machines and small
focused pull requests help most.

## Reporting a bug

Open an issue (or post in the [Discord server](https://discord.gg/rwzRemBWDt)) with:

- what you did, what you expected and what happened;
- your OS and version, and your audio device and driver (WASAPI, ASIO, ALSA...);
- the plugin or voice involved, if any (name and version; never attach a voicebank);
- if Label crashed, the backtrace file it left: `%LOCALAPPDATA%\Label\Crashes` on Windows
  (a plugin helper's crash: `%APPDATA%\Label\Crashes\plugin-helper-*.txt`), `~/.config/Label/Crashes`
  on Linux.

## Pull requests

- Work on a branch and open a pull request to `main`. Keep each PR to one topic.
- **Commit with your GitHub noreply address** (find it at https://github.com/settings/emails).
  Enable the repo's commit checks once per clone: `git config core.hooksPath .githooks`.
  Older commits in the history carry personal addresses; that history stays as it is, so please
  don't send changes that rewrite it.
- **Every change lands with a test** where one can be written: C++ in `tests/unit` (doctest), UI
  logic in `tests/ui`, whole-app behaviour in `tests/e2e`. A change to how voices sound updates the
  golden audio in `tests/golden` and says why.
- **Keep all three platforms building.** Wrap platform-only code in `#if JUCE_WINDOWS` /
  `JUCE_LINUX` / `JUCE_MAC` (C++) or `if(WIN32)` / `if(APPLE)` (CMake).
- Write the PR description in plain English: what changed, why, and how you checked it.
- By contributing, you agree that your contribution is licensed under the AGPLv3, like the rest of
  Label.

## Rules of the codebase

- **Clean room.** Never decompile, disassemble or copy code or assets from Logic, Synthesizer V,
  VOCALOID, Piapro Studio or any other closed tool. Use public documentation and open-source code
  with a compatible licence only, and credit every dependency in `THIRD_PARTY.md`. Ask in the PR
  before adding a dependency whose licence isn't MIT, BSD, Apache or GPL-compatible.
- **No voices in the repo.** Label never bundles or downloads voicebanks; tests sing with a voice
  they generate (`tests/unit/TestVoice`).
- **The audio thread** never allocates, locks, does file I/O or calls the UI. Vocal rendering runs
  on worker threads into a render cache; the audio thread only plays finished audio.
- **No lost work.** `project.json` carries a format version, and every format change ships a
  migration and a test that opens the old version.
- **One name in one place.** The app's name and identifiers live only in `product.json`.

`CLAUDE.md` has the longer list of rules, plus the lessons learned the hard way (JUCE and
Tracktion pitfalls, threads, plugin helpers). It is written for coding agents but is worth a read
for people too.

## Building and testing

See the [README](README.md#build). On a Mac, start with [docs/mac-guide.md](docs/mac-guide.md):
macOS builds and its unit tests pass, but nobody has used the app on a Mac yet, so trying it there is the
most useful contribution right now.

## Using an AI coding agent

Welcome. Have it read `CLAUDE.md` first (Claude Code does this on its own). You stay responsible
for what you submit: run the tests and read the diff before opening a PR.
