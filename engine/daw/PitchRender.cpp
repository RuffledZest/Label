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

bool render (const Reader& read, juce::int64 length, int channels, double sampleRate, const std::vector<Shift>& shifts,
             const Writer& write, const std::function<bool()>& stop)
{
    if (channels <= 0 || length <= 0 || ! (sampleRate > 0.0))
        return false;

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault (channels, (float) sampleRate);
    stretch.setFormantFactor (1.0f, true); // a voice's vowels stay where they were

    // Played at its own speed, the stretcher's output lags its input by its latency. Primed with
    // that much input first (outputSeek), its output starts with the recording's first sample;
    // the input runs on past the end (silence) to bring the last samples out.
    const auto ahead = stretch.outputSeekLength (1.0f);

    // A change of shift is heard a block's spectrum later than it's set: aimed that far ahead.
    const auto aim = stretch.outputLatency();
    auto semitonesFor = [&] (juce::int64 sample) { return (float) shiftAt (shifts, (double) (sample + aim) / sampleRate); };

    // The recording from `start`, zeros past its end.
    juce::AudioBuffer<float> part;
    auto readPart = [&] (juce::int64 start, int count) -> bool
    {
        part.setSize (channels, count, false, false, true);
        part.clear();
        const auto available = (int) std::min<juce::int64> (count, std::max<juce::int64> (0, length - start));
        return available <= 0 || read (start, available, part);
    };

    if (! readPart (0, ahead))
        return false;
    stretch.setTransposeSemitones (semitonesFor (0));
    stretch.outputSeek (channelsFrom<const float> (std::as_const (part), 0), ahead);

    juce::AudioBuffer<float> out (channels, blockSize);
    for (juce::int64 at = 0; at < length; at += blockSize)
    {
        if (stop && (at & 0xffff) == 0 && stop())
            return false;

        const auto count = (int) std::min<juce::int64> (blockSize, length - at);
        if (! readPart (ahead + at, count))
            return false;
        stretch.setTransposeSemitones (semitonesFor (at));
        stretch.process (channelsFrom<const float> (std::as_const (part), 0), count, channelsFrom<float> (out, 0), count);
        if (! write (out, count))
            return false;
    }
    return true;
}

juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& recording, double sampleRate, const std::vector<Shift>& shifts,
                                 const std::function<bool()>& stop)
{
    const auto channels = recording.getNumChannels(), length = recording.getNumSamples();
    juce::AudioBuffer<float> out (channels, length);

    if (std::none_of (shifts.begin(), shifts.end(), [] (const Shift& s) { return s.semitones != 0.0 && s.end > s.start; })
        || channels == 0 || length == 0 || ! (sampleRate > 0.0))
    {
        out.makeCopyOf (recording);
        return out;
    }

    int written = 0;
    const auto done = render ([&] (juce::int64 start, int count, juce::AudioBuffer<float>& into)
                              {
                                  for (int c = 0; c < channels; ++c)
                                      into.copyFrom (c, 0, recording, c, (int) start, count);
                                  return true;
                              },
                              length, channels, sampleRate, shifts,
                              [&] (const juce::AudioBuffer<float>& from, int count)
                              {
                                  for (int c = 0; c < channels; ++c)
                                      out.copyFrom (c, written, from, c, 0, count);
                                  written += count;
                                  return true;
                              },
                              stop);
    if (! done)
        return {};
    return out;
}

} // namespace label::pitchrender
