# The AI assistant: plan (7 Dec 2026)

In version one, after the Label Vocal plugin (owner, 7 Dec). The decisions of 4 Dec stand
(docs/feature-spec.md, "AI assistant"): users bring their own AI and key, two ways in (a chat panel
and a local tool server for their own agent), the AI gets Label's commands as tools and nothing
else, everything it does can be undone. First slice: the chat panel, your own key, the AI making
tracks, clips, notes and lyrics and mixing them. Audio analysis is a later slice.

## Progress

- **Step 1 built (7 Dec 2026)** (branch pc/ai-step1-tools): `engine/ai/Tools`, 24 tools (get_song,
  get_notes, tempo and time signature, tracks, MIDI clips, notes, lyrics, language, moving and
  deleting clips, volume, pan, mute, solo, built-in effects and their parameters, sends, play,
  stop), positions in beats (converted with the song's tempo), every argument checked before
  anything is sent. Session: `beginTurn`/`endTurn` (one undo step "AI: ..." per request, with
  Tracktion's `UndoTransactionInhibitor` holding off its own timed steps), and the commands
  `ai.tools`, `ai.run` (a list of calls as one turn), `ai.beginTurn`/`ai.call`/`ai.endTurn` (a turn
  whose calls use each other's results; one left open a minute ends itself; opening a song ends
  it). Deleting a track or clip the AI didn't make in this turn is refused as `needsConfirmation`
  unless the client asked the user (`confirmDeletes`). Tests: tests/unit/AiToolsTests.cpp (a fake
  Session), tests/e2e/ai-tools-test.mjs (the real one; breaking the turn grouping fails it).
- **Step 2 in progress:** `engine/ai/Provider` (Anthropic Messages API and OpenAI-compatible chat,
  streamed; each conversation keeps its history in its provider's own format, so Anthropic's
  thinking blocks go back unchanged; overloaded/rate-limited requests tried twice more; errors in
  words), `engine/ai/Keys` (Windows Credential Manager, macOS Keychain; Linux keeps the key until
  Label closes for now). Anthropic defaults: Claude Opus 5.5, effort medium, API version
  2026-10-21, server-side refusal fallback (`fallbacks: "default"`) on the current Claude models.

## How it works

- **Tools are Label's commands.** A curated catalogue (`engine/ai/Tools`) of the Session commands
  the UI already sends, each with a description and a JSON schema the AI reads: read the song (a
  compact summary, a track, a clip's notes), add and name tracks (instrument presets, vocal tracks
  with a voice the user already uses), MIDI clips, notes, lyrics, tempo and time signature, volume,
  pan, mute, solo, built-in effects, sends, play/stop/seek, undo. Not tools: opening or saving files,
  exporting, plugin scanning, settings, recording, anything outside the song. One catalogue serves
  the chat panel and the tool server.
- **One request, one undo step.** Everything the AI does for one message is a single "AI: ..." undo
  step; the user watches it happen live. Deleting a track or clip the user made asks first.
- **Providers.** Two adapters cover the list from 4 Dec: Anthropic's Messages API, and the
  OpenAI-compatible chat API (OpenAI, Gemini's OpenAI-compatible endpoint, Qwen, and local models in
  Ollama or LM Studio). Requests go straight from Label to the provider the user chose, streamed.
- **Keys** live in the system's credential store (Windows Credential Manager, macOS Keychain, Linux
  Secret Service), never in songs or preferences, and are only read by the engine when it sends a
  request: the web page never holds them.
- **The agent loop runs in the engine** (C++, `engine/ai/Agent`): it sends the conversation and the
  tools, runs the tool calls the AI makes through the catalogue, sends back the results, and streams
  text and tool cards to the chat panel (`ui/src/assistant`, React). A Stop button ends a turn.
- **For your own agent (MCP):** `LabelMCP`, a small helper the user's agent starts (Claude Code,
  Codex, ...), speaks MCP over stdin/stdout and passes tool calls to the running Label over a named
  pipe, as a second launch of Label already does. No network port is opened. Off until the user
  turns it on in Preferences, which shows the one line to add it to their agent.

## Steps

1. **Tool catalogue and runner** (engine), unit tests per tool, one undo step per turn.
2. **Keys and providers:** credential store per OS; Anthropic and OpenAI-compatible streaming over
   JUCE's HTTPS. Tested against a local mock server (tests/e2e), no real key needed.
3. **Agent loop and chat panel:** streaming text, tool cards, Stop, "Undo this", provider/model/key
   settings. e2e with the mock provider playing a scripted session (it asks for a song, the mock AI
   calls tools, the song appears, one undo removes it).
4. **MCP helper:** `LabelMCP` (tools/list, tools/call), Preferences switch, an e2e test that speaks
   MCP to it against a running Label.
5. **Done when:** with a real provider, "make a 4-bar loop at 90 BPM: a bass line, chords and a vocal
   singing 'la la la'" builds it in Label and one undo removes it; the same request from Claude Code
   through LabelMCP works too.

## Decided (owner, 7 Dec 2026: "go with yours")

1. **The agent loop runs in the engine** (C++): the key and the network stay in one place; the chat
   panel is a view.
2. **Providers in the first slice:** Anthropic and the OpenAI-compatible API (OpenAI, Gemini, Qwen,
   Ollama, LM Studio).
3. **The tool server is the stdio helper** (LabelMCP): no port.
4. **Changes apply live**, one undo step per request; Label asks only before deleting tracks or clips
   the user made.
5. **The real check:** the owner's own key for one provider, or a local model (installing Ollama or
   LM Studio is asked first). The mock server covers everything else.
