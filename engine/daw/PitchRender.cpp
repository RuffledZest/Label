#include "daw/PitchRender.h"

#include "daw/AudioPitch.h"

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

bool flattens (const std::vector<Shift>& shifts)
{
    return std::any_of (shifts.begin(), shifts.end(), [] (const Shift& s) { return s.drift > 0.0 && s.end > s.start; });
}

namespace
{
    /** Sums over `half` frames either side of each frame (a running box). */
    std::vector<double> boxed (const std::vector<double>& x, int half)
    {
        const auto n = (int) x.size();
        std::vector<double> sums (x.size(), 0.0), total (x.size() + 1, 0.0);
        for (int i = 0; i < n; ++i)
            total[(size_t) i + 1] = total[(size_t) i] + x[(size_t) i];
        for (int i = 0; i < n; ++i)
            sums[(size_t) i] = total[(size_t) std::min (n, i + half + 1)] - total[(size_t) std::max (0, i - half)];
        return sums;
    }
}

std::vector<float> driftFix (const std::vector<Shift>& shifts, const std::vector<float>& hz)
{
    constexpr auto frame = audiopitch::framePeriod;
    std::vector<float> fix (hz.size(), 0.0f);
    const auto half = (int) std::lround (driftWindow / frame / 2.0);
    const auto full = (double) (2 * half + 1) * (2 * half + 1); // the weight of a window all voiced

    for (const auto& shift : shifts)
    {
        if (! (shift.drift > 0.0))
            continue;

        // The stretch's frames, as a note's: from its start's frame up to (not with) its end's.
        const auto from = std::max (0, (int) std::lround (shift.start / frame));
        const auto to = std::min ((int) hz.size(), (int) std::lround (shift.end / frame));
        if (to <= from)
            continue;

        // Its centre: the median of the voiced pitch in its middle (without its first and last
        // fifths, the glides in and out), as a note's pitch; or of all of it if the middle has none.
        auto centreOf = [&] (int a, int b)
        {
            std::vector<double> voiced;
            for (int i = a; i < b; ++i)
                if (hz[(size_t) i] > 0.0f)
                    voiced.push_back (audiopitch::midiOf (hz[(size_t) i]));
            if (voiced.empty())
                return std::numeric_limits<double>::quiet_NaN();
            std::sort (voiced.begin(), voiced.end());
            const auto m = voiced.size() / 2;
            return voiced.size() % 2 == 1 ? voiced[m] : 0.5 * (voiced[m - 1] + voiced[m]);
        };
        const auto trim = (to - from) / 5;
        auto centre = centreOf (from + trim, to - trim);
        if (std::isnan (centre))
            centre = centreOf (from, to);
        if (std::isnan (centre))
            continue; // nothing voiced: nothing to flatten

        // The pitch averaged over the stretch's voiced frames near its centre only (a box, twice):
        // a frame an octave off (the tracker slipping) or a scoop doesn't drag the average.
        std::vector<double> pitch ((size_t) (to - from), 0.0), weight ((size_t) (to - from), 0.0);
        for (int i = from; i < to; ++i)
            if (const auto midi = hz[(size_t) i] > 0.0f ? audiopitch::midiOf (hz[(size_t) i]) : 0.0;
                hz[(size_t) i] > 0.0f && std::abs (midi - centre) <= driftReach)
            {
                pitch[(size_t) (i - from)] = midi;
                weight[(size_t) (i - from)] = 1.0;
            }
        const auto sums = boxed (boxed (pitch, half), half), weights = boxed (boxed (weight, half), half);

        // The fix over the stretch and its ramps (they reach rampSeconds / 2 past either end, as a
        // shift's do), each frame past an end holding the end's value.
        const auto first = std::max (0, (int) std::ceil ((shift.start - rampSeconds / 2.0) / frame - 1.0e-9));
        const auto last = std::min ((int) hz.size() - 1, (int) std::floor ((shift.end + rampSeconds / 2.0) / frame + 1.0e-9));
        for (int i = first; i <= last; ++i)
        {
            const auto k = (size_t) (std::clamp (i, from, to - 1) - from);
            if (! (weights[k] > 0.0))
                continue;
            const auto drift = sums[k] / weights[k] - centre;
            const auto seconds = i * frame;
            const auto in = std::clamp ((seconds - (shift.start - rampSeconds / 2.0)) / rampSeconds, 0.0, 1.0);
            const auto out = std::clamp (((shift.end + rampSeconds / 2.0) - seconds) / rampSeconds, 0.0, 1.0);
            // Where less than a quarter of the averaging window has pitch to go on (a long
            // unvoiced or slipped part), the fix fades with it rather than stopping dead.
            const auto sure = std::min (1.0, weights[k] / (0.25 * full));
            const auto amount = std::clamp (-drift * std::min (shift.drift, 1.0), -driftReach, driftReach) * sure;
            fix[(size_t) i] += (float) (amount * std::min (in, out));
        }
    }
    return fix;
}

double fixAt (const std::vector<float>& fix, double seconds)
{
    const auto at = seconds / audiopitch::framePeriod;
    if (fix.empty() || ! (at >= 0.0) || at > (double) (fix.size() - 1))
        return 0.0;
    const auto i = (size_t) at;
    if (i + 1 >= fix.size())
        return fix[i];
    const auto t = at - (double) i;
    return fix[i] + (fix[i + 1] - fix[i]) * t;
}

bool render (const Reader& read, juce::int64 length, int channels, double sampleRate, const std::vector<Shift>& shifts,
             const Writer& write, const std::function<bool()>& stop, const std::vector<float>& fix)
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
    auto semitonesFor = [&] (juce::int64 sample)
    {
        const auto seconds = (double) (sample + aim) / sampleRate;
        return (float) (shiftAt (shifts, seconds) + fixAt (fix, seconds));
    };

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
                                 const std::function<bool()>& stop, const std::vector<float>& fix)
{
    const auto channels = recording.getNumChannels(), length = recording.getNumSamples();
    juce::AudioBuffer<float> out (channels, length);

    if ((std::none_of (shifts.begin(), shifts.end(), [] (const Shift& s) { return s.semitones != 0.0 && s.end > s.start; })
         && std::all_of (fix.begin(), fix.end(), [] (float f) { return f == 0.0f; }))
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
                              stop, fix);
    if (! done)
        return {};
    return out;
}

} // namespace label::pitchrender
