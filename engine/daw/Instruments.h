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
    const char* group;   // what it is listed under in the browser; "" for the first few, in every menu
};

/** Label's built-in sounds: Tracktion's 4OSC synth with our own settings, the drum sampler
    (dsp/DrumSampler) and its kits, the sampler, and the modelled Japanese ones (dsp/JapaneseInstruments). */
const std::vector<Preset>& presets();

/** Creates the instrument plugin for a preset id ("keys", "bass", ...). Falls back to "keys". */
te::Plugin::Ptr create (te::Edit&, const juce::String& presetId);

/** Puts another instrument on an instrument track, in the old one's place: its clips, effects and
    mix stay; the old one's automation goes with it. A track still named after its old sound takes
    `name`. In whatever undo step is open. */
void replace (te::AudioTrack&, const te::Plugin::Ptr&, const juce::String& name);

/** Label's track kind, stored on the Tracktion track: "audio", "instrument", "vocal" or "bus". */
juce::String kindOf (const te::Track&);
void setKind (te::Track&, const juce::String& kind);

/** Label's settings for a clip Tracktion has just made (te::EngineBehaviour::newClipCreated; the
    app's and the unit tests' engines both call it). A MIDI clip plays through Tracktion's beat-based
    node (no "proxy"): when its notes change during playback, that node stops the notes that no
    longer play. The other node left them sounding until playback stopped, so a deleted note or a
    take switched mid-note droned on. Copies, pastes and splits keep the setting with the clip. */
void newClipCreated (te::Clip&);

/** Plugins the user added (instruments and effects), in order, excluding the
    track's own volume/pan and meter (shown as the track's controls), a bus's
    return / a track's sends (shown in the strip's Sends section, see Sends.h) and a
    Vocal track's voice (shown as the track's voicebank, see Vocals.h). */
juce::Array<te::Plugin*> userPlugins (te::AudioTrack&);

/** Inserts a user plugin after the existing user plugins (before volume/pan). */
void appendUserPlugin (te::AudioTrack&, const te::Plugin::Ptr&);

/** Moves an effect to `index` among `dest`'s user plugins (counted without the moved one), or
    with `copy` puts a copy of it there: its settings, not its automation, which stays with the
    original. The same track or another; a move keeps the plugin itself (a third-party plugin
    isn't reloaded) and its automation goes with it. The index is kept after the track's
    instrument and before its fader section (pre-fader sends, volume/pan). Recorded in the edit's
    undo history, in whatever step is open.
    Only a track's or bus's own effects move (isMovableEffect): not its instrument or voice (the
    track's sound, first), its sends, fader or input stage, nor the master's effects. A lane open
    for one of its parameters is shown on the destination too.
    Returns the plugin now there, or nullptr if it can't go (not a movable effect, or a copy that
    couldn't be made). */
te::Plugin* placeUserPlugin (te::Plugin&, te::AudioTrack& dest, int index, bool copy);

/** True for an effect the user put on a track or bus (one of its userPlugins, not its instrument). */
bool isMovableEffect (te::Plugin&);

} // namespace label::instruments
