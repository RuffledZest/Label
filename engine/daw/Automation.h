#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Automation: parameters that change over the song.

    Tracktion keeps an automation curve on every AutomatableParameter and plays it back
    (and records it live, see AutomationRecordManager); Label adds the lanes the user sees.

    A lane is named by its parameter's key, "<plugin item id>/<param id>": a track's volume
    and pan (its VolumeAndPan plugin, params "volume" and "pan"), a send's level (the Aux
    Send plugin, "send level"), or a parameter of a built-in effect or instrument, or of a
    third-party plugin running in a helper (hasLanes). Values
    are the parameter's own (volume and send levels are fader positions 0..1, pan -1..1),
    so the UI draws exactly what plays. Points are flat [seconds, value, curve, ...]; curve
    is Tracktion's shape of the segment after the point (0 straight, -1..1 bent).

    Each track has an automation mode (Tracktion's, per track): read plays the curves;
    touch writes while a control is held, latch from the first touch until playback stops,
    write from the start of playback (then becomes latch, as in Tracktion and Logic).

    Which lanes are open is kept on the track's state (not undoable: it is a view, like
    scrolling), and saved with the song.

    The master channel has lanes too (its volume, pan and built-in effects), drawn and played
    but not recorded live: Tracktion keeps the master's volume and effects outside any track, so
    no track mode applies to them. Folder tracks (arranging step 4b) have lanes for their volume
    and pan the same way: drawn and played, not recorded live (a folder has no automation mode).

    Third-party plugins running in a helper have lanes too (mixing step 7, hasLanes); not yet
    timestamped within a block, nor automation that moves with clips.
*/
namespace label::isolation { class IsolatedPlugin; }

namespace label::automation
{

namespace te = tracktion::engine;

/** The parameter a key names, or nullptr (also for parameters Label doesn't automate). */
te::AutomatableParameter* find (te::Edit&, const juce::String& key);

juce::String keyOf (te::AutomatableParameter&);

/** Every parameter of a track that can have a lane, in menu order: volume, pan, sends,
    then the track's built-in effects and instrument. */
juce::Array<te::AutomatableParameter*> parametersOf (te::AudioTrack&);

/** The master's parameters that can have a lane: volume, pan, then its built-in effects. */
juce::Array<te::AutomatableParameter*> masterParameters (te::Edit&);

/** A folder's parameters that can have a lane: its volume and pan. */
juce::Array<te::AutomatableParameter*> folderParameters (te::FolderTrack&);

/** { mode, volume, pan, lanes: [{ key, name, kind, min, max, value, shown, points }] }: the
    keys of the track's volume and pan, and the lanes that are open or have points, open ones
    first in the order they were opened. */
juce::var describe (te::AudioTrack&);

/** The same for the master (mode is always "read": its lanes are drawn, not recorded). */
juce::var describeMaster (te::Edit&);

/** The same for a folder (mode is always "read", as for the master). */
juce::var describeFolder (te::FolderTrack&);

/** Replaces a curve's points (flat [seconds, value, curve, ...]); values are clamped to the
    parameter's range, points sorted by time. Returns false for malformed input. */
bool setPoints (te::AutomatableParameter&, const juce::var& flatPoints, juce::UndoManager*);

juce::var pointsOf (te::AutomatableParameter&);

/** Opens or closes a lane of a track or folder. Opening one `instead` of an open lane puts it in
    that lane's place. */
void setShown (te::Track&, const juce::String& key, bool shown, const juce::String& instead = {});
juce::StringArray shownLanes (te::Track&);
/** Takes the shown-lanes list off a copy of a track's state (it names lanes by this song's ids). */
void forgetLanes (juce::ValueTree trackState);

/** The master's open lanes (kept on the edit's master volume state). */
void setMasterShown (te::Edit&, const juce::String& key, bool shown, const juce::String& instead = {});
juce::StringArray shownMasterLanes (te::Edit&);

/** True if the key names one of the master's parameters. */
bool isMasterParameter (te::Edit&, te::AutomatableParameter&);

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
    their user values, and without the curves (the song saves those itself). For a third-party
    plugin in a helper with automation (savesSettledState): its settings as of its last real
    change (IsolatedPlugin::settledState), so playing never changes what the song saves. */
juce::ValueTree stableStateOf (te::Plugin&);

/** True for an automated third-party plugin in a helper: stableStateOf gives its settled
    settings, so the song's writer doesn't ask it for (or store) its live ones. */
bool savesSettledState (te::Plugin&);

/** True if the plugin's parameters can have lanes: built-in plugins, and third-party ones in a
    helper (mixing step 7). Not third-party plugins run inside Label (yet): their settings
    can't be kept apart from what playback does to them; one with curves already keeps them. */
bool hasLanes (te::Plugin&);

/** The isolated plugin behind a third-party one in a helper, or null. */
isolation::IsolatedPlugin* isolatedOf (te::Plugin&);

/** How project.json names a plugin's parameter: Tracktion's id, or for a third-party plugin its
    own id ("native:<id>"), which stays put when an update of the plugin reorders them; and the
    parameter a saved name means. */
juce::String savedIdOf (te::AutomatableParameter&);
te::AutomatableParameter* findBySavedId (te::Plugin&, const juce::String& id);

/** True if a property change on this tree is only playback following a curve. */
bool isPlaybackChange (te::Edit&, const juce::ValueTree&, const juce::Identifier&);

/** Current values of every automated parameter, by key (for the tick while playing). */
juce::var liveValues (te::Edit&);

/** Keeps the curve after a recorded pass as it was.

    Tracktion ends a touch, latch or write pass on the last value it wrote, with no point where
    the earlier curve takes over again, so the line runs from there to the earlier curve's next
    point: touching the middle of a slow fade bent the rest of it. While a parameter is watched,
    its curve is remembered when a pass starts; when the pass ends, a point on the earlier curve
    goes in just after it (a short glide back, so volume doesn't click), and everything after
    plays as before. That point is part of the pass's undo step (it goes in a moment after the
    pass ends, well inside the 350 ms before Tracktion starts a new undo transaction).

    Lives as long as the song's Edit (destroy it first). Call watch() before playback starts and
    before a control is grabbed: it picks up parameters added since. Message thread only. */
class PassKeeper : private te::AutomatableParameter::Listener,
                   private juce::Timer
{
public:
    explicit PassKeeper (te::Edit&);
    ~PassKeeper() override;

    void watch();

    /** The glide back to the earlier curve (shorter when its next point is closer). */
    static constexpr double glideSeconds = 0.05;

private:
    struct Watched
    {
        te::AutomatableParameter::Ptr param;
        juce::ValueTree before; // the curve when the pass started; invalid when not recording
        bool ended = false;     // the pass is over; restore once Tracktion has written it
    };

    te::Edit& edit;
    std::vector<Watched> watched;

    void curveHasChanged (te::AutomatableParameter&) override {}
    void recordingStatusChanged (te::AutomatableParameter&) override;
    void timerCallback() override;
    void finish (Watched&);
    void restoreAfterPass (te::AutomatableParameter&, const juce::ValueTree& before);
};

} // namespace label::automation
