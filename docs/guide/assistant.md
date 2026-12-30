# The assistant

How to ask an AI to write, arrange and mix for you, and how to let your own agent work on a song. It's
optional and off until you set it up with your own AI account.

## Set it up

1. Press **Assistant** in the transport bar. The panel opens on the right; the browser stays on the left,
   so both can be open. Drag its inner edge to make it wider or narrower.
2. Press **Set up the assistant** (or **Settings** on the panel's bar).
3. Choose a **Provider**: **Anthropic (Claude)**, or **OpenAI-compatible** for OpenAI, Gemini, Qwen or a
   model on this computer in Ollama or LM Studio. **Address** and **Model** are filled in for you; change
   them if your provider says so.
4. Paste your **Key** and press **Save**. A model on this computer may need no key.

The key is kept in Windows Credential Manager or your Keychain, never in your songs. On Linux it is kept
only until Label closes. **Remove the saved key** takes it out.

With Anthropic you can also choose the **Effort** (how hard the model thinks before it answers), and tick
**If Claude declines for safety, try another Claude model**.

## Ask for changes

- Type what you want and press **Enter**; hold Shift as you press Enter for a new line instead. "Make a
  4-bar bass line at 90 BPM", "Add a vocal that sings la la la over the first two bars", "Turn the bass
  down 3 dB and put reverb on the vocal".
- The answer comes in as it is written, with a line under it for each change it made: ✓ when it worked,
  "didn't work" when it didn't.
- **Stop** ends a request part way. What it changed so far stays, and can be undone.
- It is told what you have selected and which clip is open in an editor, so you can select notes or clips
  first and say "make these louder" or "move this up an octave".
- It can use your own plugins too: "put my compressor on the vocal and set its threshold to -18 dB". It finds
  a control by its name and sets it to what it should read. Scan for your plugins once first, in **File → Plugins…**.
- It can make tracks and clips, write notes, lyrics and drum parts, set the tempo and time signature,
  change sounds and effects, mix (volume, pan, mute, solo, sends), repeat sections, and choose a vocal
  track's voice.
- It can measure how the song sounds. Ask "is the mix too loud?", "which track is loudest in the chorus?" or
  "do the bass and the kick get in each other's way?". Label renders the song without playing it and gives the
  assistant its loudness, peaks, tone (sub to air) and stereo, for the mix or for each track. Playback stops
  meanwhile, and a long song takes a minute or more. It reads figures; it doesn't hear the song.

## Undo and deleting

- Everything it does for one request is one undo step, named "AI:" and the start of what you asked.
  **Undo these changes** under its answer, or **Ctrl+Z**, takes it all back.
- Before it deletes a track or clip you made, it asks: **Keep it** leaves it, the other button deletes it.
  What it made itself in the same request it can delete without asking.
- While a request runs, an edit of your own joins its undo step. Wait for the answer, or press **Stop**,
  before editing.

## One chat per song

- Each song keeps its own chat. Opening a song shows its chat again, and **Save As** takes the chat along.
  The chat of a song that was never saved goes with it.
- **New chat** starts afresh.
- When a chat grows too long for the model, or you change provider or model, the assistant carries on
  from Label's own summary of what was asked and changed, and a note in the chat says so.
- Chats are kept in Label's own data folder on this computer, never inside the song. Moving or renaming a
  song's folder outside Label leaves its chat behind.

## Your own agent

Agents such as Claude Code or Codex can work on the open song with the same tools as the assistant.

1. In the assistant's **Settings**, tick **Let AI agents on this computer use Label**. It applies at once.
2. Copy the line under it (`claude mcp add label -- "…"`, with the helper's path filled in) and run it, or
   add the same helper to your agent the way it adds tools.

- The helper talks to Label on this computer only, not over the network.
- An agent can't delete your own tracks or clips.
- An agent's changes are one undo step until it has been quiet for a couple of minutes, or you make an
  edit or press Undo yourself.
- Untick the box to stop agents using Label.

## Good to know

- What the assistant sends to your provider, and what Label keeps, is in [PRIVACY.md](../../PRIVACY.md).
  Your provider's own terms and prices apply.
- The assistant's panel is in English, also when Label's window is in Japanese.
