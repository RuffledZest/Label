# Privacy

Short version: **Label itself collects nothing and sends nothing.** No account, no analytics, no
update checks. The parts below that can send data are Microsoft's (on Windows) or ones you turn on.

## What Label keeps, on your computer only

- **Your songs**, where you save them (each song is a `.label` folder).
- **Autosave and crash recovery**, so a crash doesn't lose work: `%LOCALAPPDATA%\Label` on Windows,
  `~/.config/Label` on Linux.
- **Crash reports**, if Label or one of its helpers crashes: `%LOCALAPPDATA%\Label\Crashes`
  on Windows, `~/.config/Label/Crashes` on Linux.
  They stay there; nothing uploads them. Attach one to a bug report yourself if you like.
- **Help → Report a Problem…** opens GitHub's page for a new issue with your words, the version, your
  computer's system, processor and memory, its audio device and where Label last crashed filled in.
  Label shows all of it first, and GitHub gets it only when you continue there. **Copy and Open Discord**
  puts the same text on the clipboard and opens the invite to Label's Discord server; Discord gets it only
  if you paste and send it.
- **Sung phrases** of DiffSinger voices, so a song opens with its vocals already sung: `%LOCALAPPDATA%\Label\Sung`
  on Windows, `~/.config/Label/Sung` on Linux. At most 1 GB; the ones not used for longest go first. They hold
  the lyrics and the singing, are never uploaded, and Settings → Editing turns this off and deletes them.
- **Settings**: audio device, plugin list, voices you used, AI provider settings.
- **AI assistant chats**, one per song, in the same app-data folder (never inside the song).

## What can send data, and when

- **The AI assistant, only if you set it up.** It sends your requests, the chat, and a summary of
  the song (tracks, notes, lyrics, mix settings) to the provider you chose (Anthropic, or any
  OpenAI-compatible service, which can be a model on your own computer), with your key. Your key is
  kept in the system's credential store (Windows Credential Manager, the macOS Keychain); on Linux
  it is kept only while Label runs. What the provider does with it is in their terms.
- **LabelMCP**, if you allow outside agents: it talks to an agent on your own computer (Claude Code,
  Codex...) through a local pipe, not the network. What that agent sends to its AI provider is up to
  the agent.
- **Microsoft WebView2 (Windows).** Label's window is drawn by WebView2, Microsoft's Edge engine,
  which Label uses with Microsoft's default settings:
  - it sends Microsoft the "required diagnostic data" it needs for performance and reliability, and
    optional diagnostic data if you allow it in Windows (Settings > Privacy & security > Diagnostics
    & feedback);
  - it sends crash reports from its own processes to Microsoft;
  - it includes **Microsoft Defender SmartScreen**, which collects and sends your information to
    Microsoft. See the [Microsoft Privacy Statement](https://privacy.microsoft.com/privacystatement)
    and [Microsoft Edge's privacy page](https://learn.microsoft.com/en-us/microsoft-edge/privacy-whitepaper/).
- **ONNX Runtime** (runs DiffSinger voices, in the voice helper only). Microsoft's official build is
  used, with its telemetry switched off (`ORT_DISABLE_TELEMETRY=1` and its API call). Checked on
  Windows: the helper makes no network connections. Microsoft's Windows build still records a few
  start-up events through Windows' own event tracing, which Windows handles under your diagnostic
  data setting. Label will switch to its own ONNX Runtime build without telemetry when Microsoft's
  source code is available again.
- **Plugins** you load (VST3, CLAP) are other people's software and may do their own thing; check
  their makers' terms.

## Voices

Label never downloads or bundles voices. It only reads voice folders you point it to.

## Questions

Open an issue on the project page. This page changes only with Label's source, so its history shows
every change.
