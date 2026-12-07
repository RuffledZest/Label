#pragma once

#include "ai/Provider.h"

#include <juce_core/juce_core.h>

/** The assistant's chat, kept per song (docs/plan-ai.md step 5, part 2).

    A song's chat lives in Label's app data (Chats/<song key>.json), never inside the song's
    folder: a song shared with someone doesn't carry what was said about it. The file holds

      { "format": "label-chat", "version": 1, "song": "<the song's folder>",
        "provider": "<protocol>|<address>|<model>",   which AI the history is for
        "history": [...],                              the provider's own messages, as sent
        "transcript": [...] }                          what the chat panel shows

    Transcript entries: { role: "user", text }, { role: "assistant", text, tools: [{ name, args,
    ok, error }], error?, stopped?, refused? }, and { role: "note", text } where the AI was given
    a summary instead of the whole chat.

    A long chat starts afresh from a summary Label writes from the transcript (what was asked,
    what changed, what the AI said), not one the AI writes: no extra request, no cost, nothing
    invented. The history itself is never edited (Anthropic's thinking blocks need it as sent). */
namespace label::ai::chat
{

constexpr int fileVersion = 1;

/** "<protocol>|<address>|<model>": a saved history only goes back to the same AI. */
juce::String providerKey (const ProviderSettings&);

/** Roughly how many tokens a history is (JSON characters / 4: errs on the large side). */
int estimateTokens (const juce::var& history);

/** How big a history may grow before the next request starts afresh from a summary: well
    inside the model's room, leaving space for the tools, the song and the answer. */
int tokenBudget (const ProviderSettings&);

/** Label's summary of a transcript for a fresh conversation: newest requests in full, older
    ones shortened, the oldest left out once it reaches maxChars. Empty for an empty transcript. */
juce::String summarise (const juce::Array<juce::var>& transcript, int maxChars = 12000);

/** The file for a song's chat (app data, keyed by its folder). */
juce::File fileFor (const juce::File& chatsFolder, const juce::File& songBundle);

/** A song's saved chat, or {} when there is none or it belongs to another song. */
juce::var read (const juce::File& chatFile, const juce::File& songBundle);

/** Writes a chat atomically (a temporary file, then a rename). An empty transcript removes the file. */
bool write (const juce::File& chatFile, const juce::File& songBundle, const juce::var& chat);

} // namespace label::ai::chat
