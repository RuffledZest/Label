#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>

/** The song's end marker, looping and the metronome.

    Every song has an end: where playback goes back to the start (looping on, the default)
    or stops (looping off). Until the user moves it, the end follows the song: 4 seconds
    after the last clip ends ("auto"). Once dragged, it stays where it was put, even if it
    cuts clips off; what lies past it doesn't play and isn't exported.

    Plain terms: Tracktion already knows how to loop a range; this keeps that range equal to
    the song's end (sync, called whenever the song changes) and stores the user's choices
    on the edit itself, so they are saved, undoable and part of "unsaved changes". */
namespace label::songend
{

namespace te = tracktion::engine;

/** How far past the last clip the automatic end sits. */
constexpr double autoPaddingSeconds = 4.0;

/** The end the user placed, or nothing when it is automatic. */
std::optional<double> manualEnd (const te::Edit&);

/** Places the end (seconds), or makes it automatic again (nullopt). */
void setManualEnd (te::Edit&, std::optional<double> seconds, juce::UndoManager*);

/** Where the song ends now (seconds): the manual end, else the last clip's end plus the
    padding (an empty song: four bars). */
double effectiveEnd (const te::Edit&);

bool isLooping (const te::Edit&);
void setLooping (te::Edit&, bool);

bool isMetronomeOn (const te::Edit&);
void setMetronome (te::Edit&, bool);

/** A bar of metronome clicks before recording starts. Saved with the song. */
bool isCountInOn (const te::Edit&);
void setCountIn (te::Edit&, bool);

/** Makes the transport loop [0, end] (or not; never while recording). Cheap when nothing changed. */
void sync (te::Edit&);

/** Called about 30 times a second while playing: with looping off, stops at the end and goes
    back to the start; with looping on, brings a playhead that was put past the end back
    into the song. Does nothing while recording. */
void enforce (te::Edit&);

} // namespace label::songend
