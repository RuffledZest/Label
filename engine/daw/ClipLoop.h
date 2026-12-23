#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <optional>

/** Clips that repeat: a stretch of a clip's content (one pass) goes round for as long as the clip
    is. Edit the content once and every repeat changes.

    Plain terms: Tracktion plays the repeats itself. While a clip repeats, its offset is how far
    into the pass it starts (0: at the pass's start), no longer how much of the content is trimmed
    off; the pass says where in the content it is. */
namespace label::cliploop
{

namespace te = tracktion::engine;

/** Where the pass is in the clip's content, and how far into it the clip starts. MIDI clips and
    audio that follows the tempo count in beats; other audio in seconds, at the clip's own speed. */
struct Loop
{
    double start = 0, length = 0, phase = 0;
};

/** Empty when the clip plays once. */
std::optional<Loop> loopOf (const te::Clip&);
inline bool loops (const te::Clip& c)       { return c.isLooping(); }
/** Whether this clip's loop counts in beats. */
bool inBeats (const te::Clip&);

/** Why this clip can't repeat, or empty when it can. */
juce::String problemWith (te::Clip&);

/** Makes the clip end at `end`. One that plays once repeats what it plays now, and its pass is
    that; one that ends within its first pass plays once again. */
void loopTo (te::Clip&, tracktion::TimePosition end);

/** Puts a clip in a place, playing from `offset` seconds: a clip that repeats may start before its
    pass does (a negative offset), and goes round to the end of one. Tidied after. */
void place (te::Clip&, tracktion::TimeRange, double offset);

/** Where a note of MidiClip::getSequenceLooped() plays. (MidiNote::getEditTimeRange is for the
    clip's own notes: it takes the loop's start off, which the looped ones have off already.) */
tracktion::TimeRange loopedNoteTime (const te::MidiNote&, const te::MidiClip&);
/** The same for one of its controller events. */
tracktion::TimePosition loopedEventTime (const te::MidiControllerEvent&, const te::MidiClip&);

/** Sets a saved loop on a clip whose place is already set (its phase is kept inside the pass). */
void restore (te::Clip&, const Loop&);

/** After a clip that repeats was trimmed, slipped or cut: its phase is inside the pass again, and
    one within a single pass plays once. */
void tidy (te::Clip&);

/** Plays once: the first pass, or less when the clip is shorter. */
void stop (te::Clip&);

/** Each repeat a clip of its own. The first is `clip`; all of them, in order. */
juce::Array<te::Clip*> separate (te::Clip& clip, juce::UndoManager*);

} // namespace label::cliploop
