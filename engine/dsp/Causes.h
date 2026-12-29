#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <functional>
#include <optional>
#include <vector>

/** Which tracks make a stretch of the song loud, boomy, muddy or harsh ("What's causing this?").

    Plain terms: given every track's sound by itself, this adds them up as the mixer does, then asks
    of each track: how would the sum measure without it? A track that takes 4 dB off the mud when it
    is left out causes the mud. That is worked out, not guessed from each track's own level, so two
    tracks that cancel each other show too: without one of them the sum gets louder. */
namespace label::causes
{

/** One track's sound: fills the buffer (two channels) from `start` in samples, silence past its end. */
using Source = std::function<void (juce::AudioBuffer<float>&, juce::int64 start)>;

struct Range { const char* id; double low, high; };

/** The parts of the hearing range a mix is complained about by. */
const std::vector<Range>& ranges();

/** The sum in one range, or its peak, and what each track does to it. */
struct Finding
{
    /** ranges(): the range's level in dB. The peak: its level in dBFS. silence if there is none. */
    double db = 0;
    /** Per source, in dB: how much lower the sum is without it (negative: it gets louder). At most `most`. */
    std::vector<double> without;
};

struct Report
{
    Finding peak;
    double peakSeconds = 0;         // where the highest peak is, from the start
    std::vector<Finding> ranges;    // as ranges()
};

inline constexpr double silence = -100.0, most = 60.0;

/** Reads all of `length` samples. Any thread but the audio thread; std::nullopt if asked to stop. */
std::optional<Report> find (const std::vector<Source>&, juce::int64 length, double sampleRate,
                            const std::function<bool()>& shouldStop = {});

} // namespace label::causes
