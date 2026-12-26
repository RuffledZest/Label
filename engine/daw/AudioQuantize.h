#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <vector>

/** Quantize for audio: the hits of recorded clips pulled to the song's grid.

    Plain terms: each hit found in a clip's file (daw/Transients) that isn't on a grid line becomes
    a warp marker (daw/WarpMarkers) on one, so the audio between two hits plays a little faster or
    slower and nothing is cut: no gaps and no clicks. Of several hits nearest the same line the
    closest one goes to it, and the others keep their distance from the hits around them (a flam
    stays a flam).

    Several clips are quantized as one: the hits of all of them make one set of moves in the song,
    and every clip gets that same set, whichever clip a hit was found in. The microphones of a drum
    kit so stay in step with each other, a snare in the overheads with the snare's own. */
namespace label::audioquantize
{

namespace te = tracktion::engine;

/** Two hits closer than this, in different clips or one, are one hit heard twice: the first counts. */
constexpr double sameHitSeconds = 0.03;

/** A song moment and where it goes, in the song's beats. */
struct Move
{
    double from = 0.0, to = 0.0;
};

/** A clip and the hits in its file, in seconds of it, in order. */
struct Source
{
    te::WaveAudioClip* clip = nullptr;
    std::vector<double> hits;
};

/** Why a clip can't be quantized, or empty. */
juce::String problemWith (const te::WaveAudioClip&);

/** Where the clips' hits go: `step` is the grid in quarter notes, `strength` how far of the way to it
    (0 to 1). Hits a clip doesn't play (outside its edges) don't count. In order; empty with no hits. */
std::vector<Move> plan (const std::vector<Source>&, double step, double strength);

/** The furthest any hit goes, in seconds. */
double furthest (const te::Edit&, const std::vector<Move>&);

/** Warps the clip so the song moments in `moves` land where they say (those its file reaches). Its own
    markers stay, moved with the audio around them. A clip that didn't follow the tempo does now, as
    with any warp marker. Undoable through the edit's undo manager. Returns an error, or empty. */
juce::String apply (te::WaveAudioClip&, const std::vector<Move>& moves);

} // namespace label::audioquantize
