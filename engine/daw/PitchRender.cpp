#include "daw/PitchRender.h"

#if JUCE_WINDOWS
 #pragma warning (push)
 #pragma warning (disable: 4127 4244 4267 4305 4456 4458)
#endif
#include <tracktion_engine/3rd_party/signalsmith-stretch/signalsmith-stretch.h>
#if JUCE_WINDOWS
 #pragma warning (pop)
#endif

#include <algorithm>
#include <cmath>

namespace label::pitchrender
{

namespace
{
    /** The shift is set afresh every this many samples. */
    constexpr int blockSize = 128;

    /** Channel pointers into `buffer` from sample `offset` (what the stretcher reads and writes). */
    template <typename Sample, typename Buffer>
    std::vector<Sample*> channelsFrom (Buffer& buffer, int offset)
    {
        std::vector<Sample*> pointers ((size_t) buffer.getNumChannels());
        for (int c = 0; c < buffer.getNumChannels(); ++c)
        {
            if constexpr (std::is_const_v<Sample>)
                pointers[(size_t) c] = buffer.getReadPointer (c) + offset;
            else
                pointers[(size_t) c] = buffer.getWritePointer (c) + offset;
        }
        return pointers;
    }
}

double shiftAt (const std::vector<Shift>& shifts, double seconds)
{
    double total = 0.0;
    for (const auto& shift : shifts)
    {
        const auto in = std::clamp ((seconds - (shift.start - rampSeconds / 2.0)) / rampSeconds, 0.0, 1.0);
        const auto out = std::clamp (((shift.end + rampSeconds / 2.0) - seconds) / rampSeconds, 0.0, 1.0);
        total += shift.semitones * std::min (in, out);
    }
    return total;
}

juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& recording, double sampleRate, const std::vector<Shift>& shifts,
                                 const std::function<bool()>& stop)
{
    const auto channels = recording.getNumChannels(), length = recording.getNumSamples();
    juce::AudioBuffer<float> out (channels, length);
    out.clear();

    if (std::none_of (shifts.begin(), shifts.end(), [] (const Shift& s) { return s.semitones != 0.0 && s.end > s.start; })
        || channels == 0 || length == 0 || ! (sampleRate > 0.0))
    {
        out.makeCopyOf (recording);
        return out;
    }

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault (channels, (float) sampleRate);
    stretch.setFormantFactor (1.0f, true); // a voice's vowels stay where they were

    // Played at its own speed, the stretcher's output lags its input by its latency. Primed with
    // that much input first (outputSeek), its output starts with the recording's first sample;
    // the input runs on past the end (silence) to bring the last samples out.
    const auto ahead = stretch.outputSeekLength (1.0f);
    juce::AudioBuffer<float> input (channels, length + ahead);
    input.clear();
    for (int c = 0; c < channels; ++c)
        input.copyFrom (c, 0, recording, c, 0, length);

    // A change of shift is heard a block's spectrum later than it's set: aimed that far ahead.
    const auto aim = stretch.outputLatency();
    auto semitonesFor = [&] (int sample) { return (float) shiftAt (shifts, (sample + aim) / sampleRate); };

    stretch.setTransposeSemitones (semitonesFor (0));
    stretch.outputSeek (channelsFrom<const float> (std::as_const (input), 0), ahead);

    for (int at = 0; at < length; at += blockSize)
    {
        if (stop && (at & 0xffff) == 0 && stop())
            return {};

        const auto count = std::min (blockSize, length - at);
        stretch.setTransposeSemitones (semitonesFor (at));
        stretch.process (channelsFrom<const float> (std::as_const (input), ahead + at), count, channelsFrom<float> (out, at), count);
    }
    return out;
}

} // namespace label::pitchrender
