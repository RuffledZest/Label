#include "daw/AudioPitch.h"

#include <world/harvest.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace label::audiopitch
{

namespace
{
    /** The signal is tracked in parts this long (seconds), each read with this much more on
        either side so the tracker has context at its edges. */
    constexpr double partSeconds = 10.0, partMargin = 0.5;

    /** The medians either side of a moment cover this long (seconds)... */
    constexpr double sideSeconds = 0.12;
    /** ...and need at least this much voiced pitch on each side to count. */
    constexpr double leastSide = 0.03;

    using Reader = std::function<void (juce::int64 start, int count, float* out)>;

    double median (std::vector<double> values)
    {
        if (values.empty())
            return std::numeric_limits<double>::quiet_NaN();
        const auto middle = values.begin() + (std::ptrdiff_t) (values.size() / 2);
        std::nth_element (values.begin(), middle, values.end());
        if (values.size() % 2 == 1)
            return *middle;
        return 0.5 * (*middle + *std::max_element (values.begin(), middle));
    }

    double medianOf (const std::vector<double>& cents, int from, int to)
    {
        from = std::max (0, from);
        to = std::min ((int) cents.size(), to);
        return from < to ? median ({ cents.begin() + from, cents.begin() + to }) : std::numeric_limits<double>::quiet_NaN();
    }

    std::vector<float> trackWith (const Reader& read, juce::int64 numSamples, double sampleRate, const std::function<bool()>& stop)
    {
        if (numSamples <= 0 || ! (sampleRate >= 8000.0))
            return {};

        const auto fs = (int) std::lround (sampleRate);
        const auto totalFrames = (int) std::floor ((double) numSamples / sampleRate / framePeriod) + 1;
        const auto partFrames = (int) std::lround (partSeconds / framePeriod);
        std::vector<float> hz ((size_t) totalFrames, 0.0f);

        HarvestOption option;
        InitializeHarvestOption (&option);
        option.frame_period = framePeriod * 1000.0;
        option.f0_floor = lowestHz;
        option.f0_ceil = highestHz;

        std::vector<float> part;
        std::vector<double> x;
        for (int firstFrame = 0; firstFrame < totalFrames; firstFrame += partFrames)
        {
            if (stop && stop())
                return {};

            const auto partStart = firstFrame * framePeriod;
            const auto from = std::max<juce::int64> (0, (juce::int64) std::floor ((partStart - partMargin) * sampleRate));
            const auto to = std::min<juce::int64> (numSamples, (juce::int64) std::ceil ((partStart + partSeconds + partMargin) * sampleRate));
            const auto length = (int) (to - from);
            if (length < 64)
                break;

            part.resize ((size_t) length);
            read (from, length, part.data());
            x.assign (part.begin(), part.end());

            const auto frames = GetSamplesForHarvest (fs, length, option.frame_period);
            std::vector<double> times ((size_t) frames), f0 ((size_t) frames);
            Harvest (x.data(), length, fs, &option, times.data(), f0.data());

            // Keep this part's own frames (the margins are the neighbours' business).
            for (int i = 0; i < frames; ++i)
            {
                const auto frame = (int) std::lround (((double) from / sampleRate + times[(size_t) i]) / framePeriod);
                if (frame >= firstFrame && frame < std::min (totalFrames, firstFrame + partFrames))
                    hz[(size_t) frame] = (float) f0[(size_t) i];
            }
        }
        return hz;
    }
}

double midiOf (double hz)
{
    return 69.0 + 12.0 * std::log2 (hz / 440.0);
}

std::vector<float> track (const float* mono, juce::int64 numSamples, double sampleRate, const std::function<bool()>& stop)
{
    return trackWith ([mono] (juce::int64 start, int count, float* out) { std::copy_n (mono + start, count, out); },
                      numSamples, sampleRate, stop);
}

std::vector<Note> notesOf (const std::vector<float>& hz)
{
    const auto n = (int) hz.size();
    const auto nan = std::numeric_limits<double>::quiet_NaN();

    // Cents (MIDI note x 100) where voiced; NaN where not. Short dropouts are bridged.
    std::vector<double> cents ((size_t) n, nan);
    for (int i = 0; i < n; ++i)
        if (hz[(size_t) i] > 0.0f)
            cents[(size_t) i] = 100.0 * midiOf (hz[(size_t) i]);

    const auto dropoutFrames = (int) std::lround (longestDropout / framePeriod);
    for (int i = 0; i < n;)
    {
        if (! std::isnan (cents[(size_t) i])) { ++i; continue; }
        auto end = i;
        while (end < n && std::isnan (cents[(size_t) end]))
            ++end;
        if (i > 0 && end < n && end - i <= dropoutFrames)
            for (int k = i; k < end; ++k)
                cents[(size_t) k] = cents[(size_t) i - 1] + (cents[(size_t) end] - cents[(size_t) i - 1]) * (k - i + 1) / (end - i + 1);
        i = end;
    }

    const auto side = (int) std::lround (sideSeconds / framePeriod);
    const auto least = (int) std::lround (leastSide / framePeriod);
    const auto shortest = (int) std::lround (shortestNote / framePeriod);

    std::vector<Note> notes;
    auto addNote = [&] (int from, int to)
    {
        if (to - from < shortest)
            return;
        // The middle, without the glides in and out.
        const auto trim = (to - from) / 5;
        notes.push_back ({ from * framePeriod, (to - from) * framePeriod, medianOf (cents, from + trim, to - trim) / 100.0 });
    };

    for (int a = 0; a < n;)
    {
        if (std::isnan (cents[(size_t) a])) { ++a; continue; }
        auto b = a;
        while (b < n && ! std::isnan (cents[(size_t) b]))
            ++b;

        // The step at each moment of this voiced run: the medians before and after it.
        std::vector<double> step ((size_t) (b - a), 0.0), middle ((size_t) (b - a), nan);
        for (int t = a + least; t <= b - least; ++t)
        {
            const auto before = medianOf (cents, std::max (a, t - side), t);
            const auto after = medianOf (cents, t, std::min (b, t + side));
            if (t < b)
            {
                step[(size_t) (t - a)] = std::abs (after - before);
                middle[(size_t) (t - a)] = 0.5 * (before + after);
            }
        }

        // Cuts: the largest steps (at least noteStepCents), the largest first, no two closer
        // than the shortest note.
        std::vector<int> order;
        for (int t = 0; t < b - a; ++t)
            if (step[(size_t) t] >= noteStepCents)
                order.push_back (t);
        std::sort (order.begin(), order.end(), [&] (int x, int y) { return step[(size_t) x] > step[(size_t) y]; });

        std::vector<int> cuts;
        for (auto t : order)
            if (std::none_of (cuts.begin(), cuts.end(), [&] (int c) { return std::abs (c - t) < shortest; }))
                cuts.push_back (t);
        std::sort (cuts.begin(), cuts.end());

        // Each cut where the pitch crosses halfway between the two notes, near the largest step.
        int from = a;
        for (auto t : cuts)
        {
            const auto halfway = middle[(size_t) t];
            const auto rising = medianOf (cents, a + t, std::min (b, a + t + side)) > halfway;
            auto cut = a + t;
            for (int k = std::max (from + 1, a + t - side / 2); k <= std::min (b - 1, a + t + side / 2); ++k)
            {
                const auto prev = cents[(size_t) k - 1], now = cents[(size_t) k];
                if (rising ? (prev < halfway && now >= halfway) : (prev > halfway && now <= halfway))
                {
                    cut = k;
                    break;
                }
            }
            addNote (from, cut);
            from = cut;
        }
        addNote (from, b);
        a = b;
    }
    return notes;
}

Analysis listen (const juce::File& file, juce::AudioFormatManager& formats, const std::function<bool()>& stop)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return {};

    const auto channels = (int) juce::jmin (2u, reader->numChannels);
    juce::AudioBuffer<float> buffer (channels, 0);
    bool failed = false;

    auto hz = trackWith ([&] (juce::int64 start, int count, float* out)
    {
        buffer.setSize (channels, count, false, false, true);
        if (! reader->read (&buffer, 0, count, start, true, channels > 1))
        {
            failed = true;
            std::fill_n (out, count, 0.0f);
            return;
        }
        std::copy_n (buffer.getReadPointer (0), count, out);
        if (channels > 1)
        {
            juce::FloatVectorOperations::add (out, buffer.getReadPointer (1), count);
            juce::FloatVectorOperations::multiply (out, 0.5f, count);
        }
    }, reader->lengthInSamples, reader->sampleRate, stop);

    if (failed || (stop && stop()))
        return {};

    Analysis result;
    result.read = true;
    result.notes = notesOf (hz);
    result.hz = std::move (hz);
    return result;
}

} // namespace label::audiopitch
