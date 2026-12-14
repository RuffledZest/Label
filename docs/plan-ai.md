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
- **Step 2 built (7 Dec 2026):** `engine/ai/Provider` (Anthropic Messages API and OpenAI-compatible chat,
  streamed; each conversation keeps its history in its provider's own format, so Anthropic's
  thinking blocks go back unchanged; overloaded/rate-limited requests tried twice more; errors in
  words), `engine/ai/Keys` (Windows Credential Manager, macOS Keychain; Linux keeps the key until
  Label closes for now). Anthropic defaults: Claude Opus 5.5, effort medium, API version
  2026-10-21, server-side refusal fallback (`fallbacks: "default"`) on the current Claude models.
- **Step 3 built (7 Dec 2026):** `engine/ai/Agent` runs the conversation on its own thread (tools
  hop to the message thread; Stop, or Label closing, never leaves it waiting there): the user's
  request, the AI's tool calls (one undo step for the request), results back, up to 25 rounds;
  asks the user (`ai.confirm`) before deleting their own work; events ai.text/tool/confirm/done/busy.
  Session: settings in Label's preferences (aiProtocol, aiBaseUrl, aiModel, aiEffort, aiFallback),
  the key under `<protocol>@<host:port>` in the credential store (so a test's local stand-in never
  touches the user's real key), commands ai.settings/setSettings/setKey/ask/stop/confirm/newChat.
  The chat panel (`ui/src/assistant`): docked on the right (Assistant in the transport bar), the
  answer streaming in, a plain record of each change under it (describeTool), Keep it / Delete
  questions, Stop, "Undo these changes", New chat, and its settings (provider, address, model,
  effort, the fallback, the key; it says where the key is kept). Tests: tests/e2e/mock-ai.mjs (a
  local stand-in speaking both protocols, streamed), ai-assistant-test.mjs (the engine loop: what
  Label sends, thinking blocks back unchanged, one undo, the question, Stop, a refused key,
  OpenAI-compatible), ai-panel-test.mjs (the panel used with clicks and typing), tests/ui/assistant.test.ts.
  - *Found on the way:* the panel read its settings once at launch, so the form could show an old
    address; a test then saved its stand-in key under the real Anthropic address and one request
    with that fake key reached api.anthropic.com (refused, 401). Fixed: the panel reads its settings
    whenever it or its settings open, and the test stops before typing a key unless the form shows
    the stand-in's address. The fake key was removed from Credential Manager.
  - Known limit: while a request runs, the user's own edits join the AI's undo step (the turn is
    open); the panel shows the assistant is working.
- **Step 4 built (7 Dec 2026):** LabelMCP (`engine/mcp/Main.cpp`) and Label's door for it
  (`engine/ai/AgentPipe.h`): a named pipe Label opens only while the user allows agents (the
  assistant's settings, which show the `claude mcp add` line); only the AI tool commands pass; an
  agent's run of calls is one undo step named for it, ended after 8 quiet seconds; outside agents
  can't delete the user's own tracks or clips. Test: tests/e2e/mcp-test.mjs. In PR #33 with step 3.
- **Step 5, the music harness, part 1 (7 Dec 2026)** (branch pc/ai-harness):
  - `engine/ai/Music`: keys (Krumhansl-Schmuckler on how long each pitch class sounds), chords by
    span, scale steps, snapping into a key, quantize with strength, ASCII note names.
  - `engine/ai/Harness`: the context with every request (the song by bar, the key Label hears,
    chords by bar, tracks and clips with ids, ranges and lyrics, the playhead, the loop range, the
    user's selection and open clip). The chat panel sends the focus; the history stays
    append-only (each request carries its own context).
  - New tools: edit_notes (add/change/remove by index, everything else about a note kept),
    transform_notes (semitones, scale steps in a key, keep in key, shift, quantize, velocity,
    lengths, legato; on clips, tracks, the selection, a bar range; reports per clip, warns about
    notes held at a clip's start and about drawn curves that stay put), analyze_clip (key, chords
    by bar, range, density, grid and how far off it, velocities, lyrics), duplicate_bars (repeat a
    section across tracks); get_notes gives indexes.
  - Anthropic requests use prompt caching (`cache_control` on the request).
  - The evaluation set: `tests/ai-evals` (8 scenarios in a musician's words, checked on the song
    that comes out; `run-evals.mjs --mock`, `--mock-lazy`, `--real --yes-it-costs`), and
    tests/e2e/ai-evals-test.mjs: done right, all 8 pass; only talking, every change fails.
- **Step 5, part 2 (8 Dec 2026)** (branch pc/ai-chat, stacked on pc/ai-harness):
  - Each song's chat is kept in Label's data folder (`Chats/<hash of the song's folder>.json`,
    `engine/ai/Chat`), never in the song: the provider's own history plus a transcript the panel
    shows again. Opening a song shows its chat (`ai.chat`); Save As takes the chat along; an
    untitled song's chat goes when the song does; New chat removes the file.
  - The same AI carries the saved conversation on exactly (`Conversation::restore`; another key is
    fine). Another provider or model, a history past the model's budget (`chat::tokenBudget`:
    Anthropic 150k, OpenAI-compatible 100k, a local model 12k, estimated as JSON characters / 4),
    or a provider saying the request is too long (`saysTooLong`; retried once in the same request)
    starts afresh from **Label's own summary** of the transcript: what was asked, what changed,
    what the AI said, newest in full, oldest left out past 12,000 characters. No extra AI call.
    The panel shows a note where that happened (`ai.note`).
  - Tests: tests/unit/AiChatTests.cpp, tests/ui/transcript.test.ts, tests/e2e/ai-chat-test.mjs.
  - Known limit: moving or renaming a song's folder outside Label leaves its chat behind.
  - Real-model run, Claude Sonnet 5.5 (owner's key, 8 Dec): 41/42 at first; the one miss was a
    bass line written an octave high (notes 41-60), fixed by giving each part its register in the
    instructions (Tools.cpp guidance). Then 42/42. Each eval run now reports tokens and an
    estimated cost per scenario (`ai.done` carries `usage`; prices in run-evals.mjs). The
    instructions and tools (~7k tokens) were written to the cache again by every new chat; a
    second cache point after them (system as a cached text block) cut a full run from about $0.18
    to $0.05, and does the same for every user's new chats.
  - Local model: Qwen3 8B passed one scenario (4/4, 33 s), but the full run ran the 16 GB laptop out
    of memory (~8 GB with the context Label's song description needs); skipped for now (owner, 8 Dec).
  - Tough cases (#38, 8 Dec): a link it can't open, a copyrighted song (explain, offer, write
    nothing), a public-domain one (must play it). Sonnet: 53/55 at first; the copyrighted song was
    refused but an original written without asking. Owner chose "explain and ask first": new
    instruction line (change nothing, offer, wait for a yes); then 4/4.
- **Step 6, done-when: MET (8 Dec 2026)** (branch pc/ai-done-when). `tests/ai-evals/done-when.mjs`
  asks for "a 4-bar loop at 90 BPM: a bass line, chords and a vocal singing 'la la la'" in Label's
  chat and from Claude Code (`claude -p`) through LabelMCP, and checks the song Label holds (tempo,
  bass register, chords, "la" lyrics incl. ら on a Japanese track, four bars, one AI undo step that
  removes it all). `--mock` / `--mock-lazy` check the checks for free.
  - Chat, Sonnet 5.5: 8/8 (11 calls, 16 s). Claude Code on Sonnet through LabelMCP: 8/8 after one
    fix (17 turns, ~$0.14).
  - *Fixed on the way:* LabelMCP ended an agent's undo step after 8 quiet seconds; Claude Code
    paused ~30 s between calls, so one undo took back only its last calls. Now the step stays open
    for two quiet minutes, and Label ends it as soon as the user edits or undoes something
    (`Session::endsAgentTurn`, `inAiCall`), so the user's edits never join the agent's step; the
    agent's next call starts a new one (LabelMCP retries on "noTurn"). Known limit: two separate
    requests to an agent with no edit of the user's between them are one undo step.
  - The built songs: `Downloads\LabelOutputFiles\AI done-when (8 Dec)`.

- **Tempo map (12 Dec 2026)** (branch pc/ai-tempo-map): the tools and the context convert seconds
  and beats through the song's tempo map (`engine/ai/SongTime.h`, the same maths as
  `ui/src/arrange/time.ts`: a beat is the time signature's denominator note). `set_tempo` takes an
  optional `from_bar` (a change at that bar, or the song's starting tempo), `remove_tempo_change`
  takes one away, and `get_song` lists `tempo_changes` by bar. Unit tests for clips, notes, moves,
  playback and duplicates across a change and in 6/8; e2e ai-tools-test adds a change and places a
  clip after it.

- **Markers (13 Dec 2026)** (branch pc/arrange-markers, arranging step 3a): the context lists the
  song's markers by bar, `get_song` has `markers` ([{ name, at }]), and `set_marker` names the
  start of a section at a bar (renames the marker there, or adds one). Unit tests in
  AiToolsTests; e2e markers-test calls it in a turn. `edit_section` duplicates, deletes or moves
  the section a marker starts (by the marker's name), as the marker's editor does
  (`section.duplicate/delete/move`); unit test in AiToolsTests, e2e in sections-test.

- **Folders and track order (14 Dec 2026)** (branch pc/ai-folders, arranging step 4): `add_folder`
  (a name, and tracks to put in it in order), `move_track` (in front of a track, into a folder, or
  to the end), `unpack_folder` (asks first, as a delete does, unless the turn made the folder) and
  `set_track_colour`, as the track headers' commands (`track.add` folder, `track.move`,
  `folder.unpack`, `track.setColour`). `get_song` gives each track's `colour`. Unit test in
  AiToolsTests; e2e ai-tools-test groups, moves, colours and unpacks in turns.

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
5. **The music harness** (owner, 7 Dec: "a proper tool, not a fancy thing"). A musician knows what
   they want and asks in a sentence: a small fix they forgot ("the second chorus needs more
   bass"), a reference or an idea, a sum ("double the tempo, keep the notes where they are"), or
   a fix for a song that is done but doesn't feel right, which may mean changing many things at
   once. The AI must do that well with whatever model the user brings, and never lose or mess up
   their work. So:
   - *Context with every request:* a compact song summary (tempo, time signature, key and scale
     Label works out, tracks, clips by bar), what the user is looking at (selection, the clip open
     in the editor, the playhead, the loop range), so "this", "here" and "the chorus" mean
     something without a round trip.
   - *Precise and bulk tools, maths in Label:* edit notes by adding, changing and removing (not
     resending a whole clip); transform notes (transpose by semitones or by scale steps, quantize
     with a strength, shift in time, scale velocity, set lengths, keep in key) on one clip, the
     selection or a bar range across tracks; read a clip's analysis (range, rhythm, chords by
     bar); duplicate or move a bar range across tracks (arrangement); list and choose voices.
     Every change reports exactly what it changed.
   - *Safety:* one undo step per request (already), nothing of the user's deleted without asking
     (already), transforms only touch what they are aimed at, and a change that would touch more
     than the request named says so.
   - *Long chats:* the conversation stays append-only (Anthropic's thinking blocks require it),
     with prompt caching of the tools and instructions; a very long chat starts afresh from a
     summary. The chat is kept with the song.
   - *Measured, not hoped:* an evaluation set (tests/ai-evals): realistic requests on starting
     songs, each checked on the resulting song (the right change, notes in key, nothing of the
     user's lost, no wasted calls). It runs against the stand-in AI on every change to the
     harness, and on real models (Claude, an OpenAI-compatible one, a local one) when the owner
     says (it costs API money); instructions and tools are tuned until the scores are good.
6. **Done when:** with a real provider, "make a 4-bar loop at 90 BPM: a bass line, chords and a vocal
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
