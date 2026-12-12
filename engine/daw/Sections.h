#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>

/** Sections (arranging step 3b): the stretch of song from a marker to the next one (the last
    marker's runs to the end of the song's content, rounded up to a bar). A section is
    duplicated, deleted or moved as a whole: every track's clips (take folders too), automation,
    tempo changes, time-signature changes and markers in it, with what follows moving up or
    along to make room.

    Plain terms: everything is worked out in beats. The song is cut at the section's edges (and
    where a copy goes), so every clip is wholly inside or outside it; then each thing gets its new
    beat (the same, shifted by the section's length, or copied into the gap); the tempo map and
    time signatures are rebuilt; and finally every clip and automation point is put at the time
    its new beat falls at. All of it goes into the edit's undo manager, so the caller's one
    transaction undoes the lot. */
namespace label::sections
{

namespace te = tracktion::engine;

/** A stretch of the song in beats, [start, end). */
struct Span
{
    double start = 0, end = 0;
    double length() const    { return end - start; }
};

/** The section that starts at a marker, or why there's none (in `why`). */
std::optional<Span> ofMarker (const te::Edit&, const juce::String& markerId, juce::String& why);

/** A copy of the section right after it (what follows moves along). An empty string, or why
    it was refused (nothing changed then). */
juce::String duplicate (te::Edit&, const juce::String& markerId);

/** Takes the section out; what follows moves up to close the gap. */
juce::String remove (te::Edit&, const juce::String& markerId);

/** Moves the section to just before another marker, or to the end of the song's content when
    `beforeMarkerId` is empty. */
juce::String move (te::Edit&, const juce::String& markerId, const juce::String& beforeMarkerId);

//==============================================================================
// The two moves everything above is made of (in beats; public for the tests).

/** Opens a gap of the span's length at `at` and fills it with a copy of the span. `at` is outside
    the span or on one of its edges. */
juce::String insertCopy (te::Edit&, Span, double at);

/** Removes the span and closes the gap. */
juce::String removeSpan (te::Edit&, Span);

} // namespace label::sections
