#pragma once

#include "dsp/DrumPads.h"

#include <tracktion_engine/tracktion_engine.h>

#include <functional>
#include <optional>

/** Slicing a loop onto the drum sampler's pads: each hit of an audio clip becomes a pad, and a MIDI
    clip plays them back in the loop's order, to be rearranged, replaced or played by hand.

    Plain terms: the loop's file isn't cut up. Every pad names the same file and the part of it that
    is its own (drums::PadSettings start and end). At the clip's own tempo the pads together sound as
    the loop did, since each part starts where the last one ends; at another tempo each hit keeps
    its sound and only the space between them changes. */
namespace label::slices
{

namespace te = tracktion::engine;

/** A part starts this long before its hit, so the short fade that hides the cut misses the hit. */
constexpr double lead = 0.003;

/** Parts of a file, in order: seconds, each to the start of the next. */
struct Slice
{
    double start = 0, end = 0;
};

/** Why this clip can't be sliced, or empty when it can. */
juce::String problemWith (const te::WaveAudioClip&);

/** The file the clip plays, and the stretch of it that's heard (its loop's one pass when it repeats). */
juce::File fileOf (const te::WaveAudioClip&);
juce::Range<double> playedPart (const te::WaveAudioClip&);

/** Where to cut `part` of a file with these hits. With more hits than `most`, the quieter ones stay
    inside the slice before them. What comes before the first hit is a slice of its own unless it's
    silent. `peakOf` gives the loudest sample of a stretch of the file. */
std::vector<Slice> cut (juce::Range<double> part, const std::vector<double>& hits, const std::function<float (juce::Range<double>)>& peakOf,
                        int most = drums::numPads);

/** Reads `file` for cut(). Empty if it can't be read. Any thread. */
std::optional<std::vector<Slice>> cutFile (const juce::File&, juce::AudioFormatManager&, juce::Range<double> part, const std::vector<double>& hits);

/** Makes the drum track below the clip's, with the slices of `path` (as a pad keeps it) on its pads
    from the lowest up, and the MIDI clip that plays them where the clip does; mutes the clip.
    Undoable through the edit's undo manager. Null if the track couldn't be made. */
te::MidiClip* toPads (te::WaveAudioClip&, const juce::String& path, const std::vector<Slice>&, juce::Colour);

} // namespace label::slices
