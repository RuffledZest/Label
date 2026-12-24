#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label::presets
{

namespace te = tracktion::engine;

/** Presets that come with Label for its own effects: a starting point for a common job, named for that
    job. Unlike the user's (daw/Presets) they are part of the app: nothing to save, delete or lose.
    A preset lists only what it changes; every other parameter goes to its default. */
struct BuiltIn
{
    const char* name;
    std::vector<std::pair<const char*, float>> values; // parameter id -> value
};

/** The ones for this kind of plugin (none for instruments and third-party plugins). */
const std::vector<BuiltIn>& builtInsFor (te::Plugin&);

/** Their names, in the order they are listed. */
juce::StringArray builtInNames (te::Plugin&);

/** The value each of the plugin's parameters has in the preset, by parameter id; empty if there's none
    by that name. */
std::vector<std::pair<juce::String, float>> builtInValues (te::Plugin&, const juce::String& name);

} // namespace label::presets
