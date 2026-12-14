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
    Returns the plugin now there, or nullptr when an instrument or a voice was asked to move
    (they're the track's sound and stay first). */
te::Plugin* placeUserPlugin (te::Plugin&, te::AudioTrack& dest, int index, bool copy);

} // namespace label::instruments
