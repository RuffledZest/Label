#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label::synth
{
namespace te = tracktion::engine;

/*  The built-in synth's choices: its oscillators' waves and voices, its filter's kind, which of its
    effects are on, and how it plays notes. Its knobs are automatable parameters like any effect's
    (plugin.setParam); these are not, so nothing but a preset could set them before. */

/** They as the synth panel wants them; void for any other plugin. */
juce::var describe (te::Plugin&);

/** Changes one, by its name in describe ("wave1" to "wave4", "voices1" to "voices4", "filter",
    "slope", "mode", "delayBeats", "distortion", "chorus", "delay", "reverb"), with the song's undo.
    An effect turned on with no level set gets one, or turning it on would change nothing.
    Returns what is wrong, or an empty string. */
juce::String set (te::Plugin&, const juce::String& key, const juce::var& value);
}
