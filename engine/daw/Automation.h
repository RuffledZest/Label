#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Automation: parameters that change over the song.

    Tracktion keeps an automation curve on every AutomatableParameter and plays it back
    (and records it live, see AutomationRecordManager); Label adds the lanes the user sees.

    A lane is named by its parameter's key, "<plugin item id>/<param id>": a track's volume
    and pan (its VolumeAndPan plugin, params "volume" and "pan"), a send's level (the Aux
    Send plugin, "send level"), or a parameter of a built-in effect or instrument. Values
    are the parameter's own (volume and send levels are fader positions 0..1, pan -1..1),
    so the UI draws exactly what plays. Points are flat [seconds, value, curve, ...]; curve
    is Tracktion's shape of the segment after the point (0 straight, -1..1 bent).

    Each track has an automation mode (Tracktion's, per track): read plays the curves;
    touch writes while a control is held, latch from the first touch until playback stops,
    write from the start of playback (then becomes latch, as in Tracktion and Logic).

    Which lanes are open is kept on the track's state (not undoable: it is a view, like
    scrolling), and saved with the song.

    Not yet: third-party (VST3) plugin parameters, the master channel, and automation that
    moves with clips.
*/
namespace label::automation
{

namespace te = tracktion::engine;

/** The parameter a key names, or nullptr (also for parameters Label doesn't automate). */
te::AutomatableParameter* find (te::Edit&, const juce::String& key);

juce::String keyOf (te::AutomatableParameter&);

/** Every parameter of a track that can have a lane, in menu order: volume, pan, sends,
    then the track's built-in effects and instrument. */
juce::Array<te::AutomatableParameter*> parametersOf (te::AudioTrack&);

/** { mode, volume, pan, lanes: [{ key, name, kind, min, max, value, shown, points }] }: the
    keys of the track's volume and pan, and the lanes that are open or have points, open ones
    first in the order they were opened. */
juce::var describe (te::AudioTrack&);

/** Replaces a curve's points (flat [seconds, value, curve, ...]); values are clamped to the
    parameter's range, points sorted by time. Returns false for malformed input. */
bool setPoints (te::AutomatableParameter&, const juce::var& flatPoints, juce::UndoManager*);

juce::var pointsOf (te::AutomatableParameter&);

/** Opens or closes a lane. Opening one `instead` of an open lane puts it in that lane's place. */
void setShown (te::AudioTrack&, const juce::String& key, bool shown, const juce::String& instead = {});
juce::StringArray shownLanes (te::AudioTrack&);

te::AutomationMode modeOf (te::AudioTrack&);
std::optional<te::AutomationMode> modeFromString (const juce::String&);
juce::String modeName (te::AutomationMode);
/** Sets the mode (not undoable, like a transport button). */
void setMode (te::AudioTrack&, te::AutomationMode);

/** True when the parameter's value comes from its curve rather than the user. */
bool isAutomated (te::AutomatableParameter&);

/** The value the user set: what the song saves for an automated parameter, whose current
    value follows its curve during playback (otherwise saving after playback would see a
    change that isn't one). */
float userValueOf (te::AutomatableParameter&);

/** The plugin state property that holds a parameter's value (Tracktion's names for them
    don't follow the parameter ids), found by asking the parameter itself; nullopt until the
    plugin has written it. */
std::optional<juce::Identifier> propertyOf (te::AutomatableParameter&);

/** A plugin's saved state with the curve-driven values of automated parameters replaced by
    their user values, and without the curves (the song saves those itself). */
juce::ValueTree stableStateOf (te::Plugin&);

/** True if a property change on this tree is only playback following a curve. */
bool isPlaybackChange (te::Edit&, const juce::ValueTree&, const juce::Identifier&);

/** Current values of every automated parameter, by key (for the tick while playing). */
juce::var liveValues (te::Edit&);

} // namespace label::automation
