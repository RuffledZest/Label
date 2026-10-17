#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label::instruments
{

namespace te = tracktion::engine;

/** A starting sound for a new instrument track. */
struct Preset
{
    const char* id;      // stable, stored nowhere but used by the UI's menu
    const char* name;    // shown to the user and used as the track name
};

/** Label's built-in sounds (Tracktion's 4OSC synth with our own settings). */
const std::vector<Preset>& presets();

/** Creates the instrument plugin for a preset id ("keys", "bass", ...). Falls back to "keys". */
te::Plugin::Ptr create (te::Edit&, const juce::String& presetId);

/** Label's track kind, stored on the Tracktion track: "audio", "instrument", "vocal" or "bus". */
juce::String kindOf (const te::Track&);
void setKind (te::Track&, const juce::String& kind);

/** Plugins the user added (instruments and effects), in order, excluding the
    track's own volume/pan and meter (shown as the track's controls), a bus's
    return / a track's sends (shown in the strip's Sends section, see Sends.h) and a
    Vocal track's voice (shown as the track's voicebank, see Vocals.h). */
juce::Array<te::Plugin*> userPlugins (te::AudioTrack&);

/** Inserts a user plugin after the existing user plugins (before volume/pan). */
void appendUserPlugin (te::AudioTrack&, const te::Plugin::Ptr&);

} // namespace label::instruments
