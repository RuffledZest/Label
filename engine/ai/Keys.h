#pragma once

#include <juce_core/juce_core.h>

/** The user's AI keys (docs/plan-ai.md): kept in the system's credential store, never in songs,
    preferences or logs, and read only by the engine when it sends a request.

    - Windows: Credential Manager (a generic credential "Label AI/<provider>").
    - macOS: the login Keychain (service "Label AI", account <provider>).
    - Linux: kept only until Label closes for now (the Secret Service comes later), and
      persistent() says so, so the settings can tell the user.

    `provider` names whose key it is: "anthropic", or "openai@<host>" for an OpenAI-compatible one. */
namespace label::ai::keys
{

/** True when a stored key survives Label closing. */
bool persistent();

/** Stores (replaces) the key. Returns an error in words, or {} when it worked. */
juce::String store (const juce::String& provider, const juce::String& key);

/** The stored key, or {} when there is none. */
juce::String read (const juce::String& provider);

/** Removes the key (nothing happens if there was none). */
void forget (const juce::String& provider);

} // namespace label::ai::keys
