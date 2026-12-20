#include "daw/Transients.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>

namespace label::transients
{

namespace
{
    /** How much a frame's spectrum must rise to be a hit: the average rise per band (a semitone
        each), in the log scale `logMagnitude` uses. Measured on the tests' sounds: drum hits rise
        0.3-0.8, plucked notes 0.16-0.48; steady noise wobbles by ~0.07 a frame (0.13 at most). */
    constexpr float minRise = 0.04f;

    /** A hit's rise must be the largest within this many frames either side (~17 ms at 44.1 kHz)… */
    constexpr int peakFrames = 3;
    /** …and above `aboveAverage` times the average rise from this many frames before it (~60 ms)
        to `peakFrames` after, plus `minRise` (the multiple keeps steady noise's wobble out). */
    constexpr int averageFramesBefore = 10;
    constexpr float aboveAverage = 1.5f;

    /** Placing a hit to the sample: the loudness is followed in blocks this long (seconds), and
        a block at least `sharpRise` times louder than the loudest of the blocks in the 15 ms before
        it is a sharp start. (15 ms: half a cycle of a 35 Hz bass, whose own crests would
        otherwise look like rises.) */
    constexpr double blockSeconds = 0.0005;
    constexpr int blocksBefore = 30;
    constexpr float sharpRise = 2.0f;

    /** Compresses a band's magnitude (1.0 = a sine at the file's peak) to a log scale with ~60 dB
        of range, so a quiet hit rises about as much as a loud one. */
    float logMagnitude (float m)
    {
        return std::log10 (1.0f + 1000.0f * m);
    }

    /** Reads frames one after another through a large buffer (a file reader's calls are slow). */
    struct FrameReader
    {
        const Reader& read;
        juce::int64 numSamples;
        std::vector<float> chunk;
        juce::int64 chunkStart = 0;
        int chunkFilled = 0;

        FrameReader (const Reader& r, juce::int64 n, int frameSize)
            : read (r), numSamples (n), chunk ((size_t) (65536 + frameSize)) {}

        /** Copies `count` samples from `start` (which may be before 0 or past the end: zeros). */
        void frame (juce::int64 start, int count, float* out)
        {
            if (start < chunkStart || start + count > chunkStart + chunkFilled)
            {
                chunkStart = start;
                chunkFilled = (int) chunk.size();
                readClamped (chunkStart, chunkFilled, chunk.data());
            }
            std::copy_n (chunk.data() + (start - chunkStart), count, out);
        }

        void readClamped (juce::int64 start, int count, float* out) const
        {
            std::fill_n (out, count, 0.0f);
            const auto from = std::max<juce::int64> (start, 0);
            const auto to = std::min<juce::int64> (start + count, numSamples);
            if (to > from)
                read (from, (int) (to - from), out + (from - start));
        }
    };
}

std::vector<double> detect (const Reader& read, juce::int64 numSamples, double sampleRate, const std::function<bool()>& stop)
{
    if (numSamples <= 0 || ! (sampleRate > 0.0))
        return {};

    // Frames of ~23 ms (1024 samples at 44.1 and 48 kHz), a new one every quarter frame.
    const auto order = juce::jlimit (8, 13, (int) std::round (std::log2 (sampleRate * 0.023)));
    const int frameSize = 1 << order, hop = frameSize / 4;

    FrameReader frames (read, numSamples, frameSize);

    // Pass 0: the file's peak, so a quiet file's hits rise as far as a loud one's.
    float peak = 0.0f;
    {
        std::vector<float> block (65536);
        for (juce::int64 at = 0; at < numSamples; at += (juce::int64) block.size())
        {
            if (stop && stop())
                return {};
            const auto n = (int) std::min<juce::int64> ((juce::int64) block.size(), numSamples - at);
            frames.readClamped (at, n, block.data());
            for (int i = 0; i < n; ++i)
                peak = std::max (peak, std::abs (block[(size_t) i]));
        }
    }
    if (peak < (float) juce::Decibels::decibelsToGain (lowestPeakDb))
        return {};
    const auto silenceLevel = peak * (float) juce::Decibels::decibelsToGain (silenceDb);

    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) frameSize, juce::dsp::WindowingFunction<float>::hann, false);

    // Bands of a semitone from ~30 Hz to 16 kHz, so each octave counts as much as any other (a
    // kick's or a bass note's rise is in a few low bins; a hi-hat's in hundreds of high ones). Where
    // a semitone is narrower than a bin (low down), each bin is a band of its own.
    std::vector<std::pair<int, int>> bands; // first and last bin
    {
        const auto binHz = sampleRate / frameSize;
        const auto top = std::min (16000.0, sampleRate / 2.0);
        int next = juce::jmax (1, (int) std::ceil (30.0 / binHz));
        for (double edge = 30.0; edge < top && next <= frameSize / 2; edge *= std::pow (2.0, 1.0 / 12.0))
        {
            const auto last = std::min (frameSize / 2, (int) std::floor (edge * std::pow (2.0, 1.0 / 12.0) / binHz));
            if (last >= next)
            {
                bands.emplace_back (next, last);
                next = last + 1;
            }
        }
    }
    const auto bandCount = (float) bands.size();
    const auto toSineUnits = 4.0f / ((float) frameSize * peak); // a Hann-windowed sine at the file's peak is 1

    // Frame i ends at sample i * hop (frame 0 is all before the file: silence), so a hit at the
    // very start rises from silence. Frames that would reach past the end aren't made: the sound
    // stopping there would sound like a hit.
    const auto numFrames = (int) (numSamples / hop) + 1;
    auto frameStart = [&] (int i) { return (juce::int64) i * hop - frameSize; };

    std::vector<float> fftData ((size_t) frameSize * 2), previous (bands.size(), 0.0f), current (bands.size());
    std::vector<float> rise ((size_t) numFrames, 0.0f);
    std::vector<bool> silent ((size_t) numFrames, true);

    for (int i = 0; i < numFrames; ++i)
    {
        if ((i & 255) == 0 && stop && stop())
            return {};

        std::fill (fftData.begin(), fftData.end(), 0.0f);
        frames.frame (frameStart (i), frameSize, fftData.data());

        double energy = 0.0;
        for (int s = 0; s < frameSize; ++s)
            energy += (double) fftData[(size_t) s] * fftData[(size_t) s];
        silent[(size_t) i] = std::sqrt (energy / frameSize) < silenceLevel;

        window.multiplyWithWindowingTable (fftData.data(), (size_t) frameSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

        float sum = 0.0f;
        for (size_t b = 0; b < bands.size(); ++b)
        {
            float m = 0.0f;
            for (int k = bands[b].first; k <= bands[b].second; ++k)
                m = std::max (m, fftData[(size_t) k]);
            current[b] = logMagnitude (m * toSineUnits);
            sum += std::max (0.0f, current[b] - previous[b]);
        }
        rise[(size_t) i] = sum / bandCount;
        std::swap (current, previous);
    }

    // Peaks: the largest rise nearby, well above the average around it, not in silence.
    struct Candidate { int frame; float strength; };
    std::vector<Candidate> candidates;
    for (int i = 1; i < numFrames; ++i)
    {
        const auto r = rise[(size_t) i];
        if (silent[(size_t) i] || r < minRise)
            continue;

        bool largest = true;
        for (int j = std::max (0, i - peakFrames); j <= std::min (numFrames - 1, i + peakFrames) && largest; ++j)
            largest = j == i || (j < i ? rise[(size_t) j] < r : rise[(size_t) j] <= r); // a flat top counts once, at its start
        if (! largest)
            continue;

        const auto from = std::max (0, i - averageFramesBefore), to = std::min (numFrames - 1, i + peakFrames);
        const auto average = std::accumulate (rise.begin() + from, rise.begin() + to + 1, 0.0f) / (float) (to - from + 1);
        if (r >= average * aboveAverage + minRise)
            candidates.push_back ({ i, r - average });
    }

    // Pass 2: each to the sample, at the steepest rise of the loudness in and around its frame.
    const auto block = juce::jmax (1, (int) std::round (sampleRate * blockSeconds));
    const auto regionBefore = frameSize / 2 + hop + block * blocksBefore, regionAfter = frameSize / 2 + hop;
    std::vector<float> region ((size_t) (regionBefore + regionAfter));

    struct Hit { double time; float strength; };
    std::vector<Hit> hits;
    for (const auto& candidate : candidates)
    {
        if (stop && stop())
            return {};

        const auto centre = frameStart (candidate.frame) + frameSize / 2;
        const auto start = centre - regionBefore;
        frames.readClamped (start, (int) region.size(), region.data());

        // The steepest rise in the waveform, or in its first difference (which keeps the highs: a
        // hi-hat over a kick still ringing louder than it rises there, not in the waveform).
        auto at = std::max<juce::int64> (0, centre); // with no sharp rise: the frame's middle
        float bestRatio = sharpRise;
        for (int signal = 0; signal < 2; ++signal)
        {
            if (signal == 1)
                for (auto s = region.size(); --s > 0;)
                    region[s] -= region[s - 1];

            const auto numBlocks = (int) region.size() / block;
            std::vector<float> loudest ((size_t) numBlocks, 0.0f);
            for (int b = 0; b < numBlocks; ++b)
                for (int s = b * block; s < (b + 1) * block; ++s)
                    loudest[(size_t) b] = std::max (loudest[(size_t) b], std::abs (region[(size_t) s]));
            const auto quiet = *std::max_element (loudest.begin(), loudest.end()) * (float) juce::Decibels::decibelsToGain (silenceDb);

            for (int b = blocksBefore; b < numBlocks; ++b)
            {
                if (loudest[(size_t) b] <= quiet)
                    continue;
                const auto before = *std::max_element (loudest.begin() + b - blocksBefore, loudest.begin() + b);
                const auto ratio = loudest[(size_t) b] / (before + 1.0e-9f);
                if (ratio <= bestRatio)
                    continue;

                // The first sample of that block at least half its loudest.
                bestRatio = ratio;
                auto s = b * block;
                while (s < (b + 1) * block - 1 && std::abs (region[(size_t) s]) < 0.5f * loudest[(size_t) b])
                    ++s;
                at = start + s;
            }
        }

        if (at >= 0 && at < numSamples)
            hits.push_back ({ (double) at / sampleRate, candidate.strength });
    }

    // Hits closer than minGapSeconds are one: the stronger rise is kept.
    std::sort (hits.begin(), hits.end(), [] (const Hit& a, const Hit& b) { return a.strength > b.strength; });
    std::set<double> kept;
    for (const auto& hit : hits)
    {
        const auto after = kept.lower_bound (hit.time);
        const auto tooClose = (after != kept.end() && *after - hit.time < minGapSeconds)
                           || (after != kept.begin() && hit.time - *std::prev (after) < minGapSeconds);
        if (! tooClose)
            kept.insert (hit.time);
    }
    return { kept.begin(), kept.end() };
}

std::vector<double> detect (const float* mono, juce::int64 numSamples, double sampleRate)
{
    return detect ([mono] (juce::int64 start, int count, float* out) { std::copy_n (mono + start, count, out); },
                   numSamples, sampleRate);
}

Result listen (const juce::File& file, juce::AudioFormatManager& formats, const std::function<bool()>& stop)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return {};

    const auto channels = (int) juce::jmin (2u, reader->numChannels);
    juce::AudioBuffer<float> buffer (channels, 0);
    bool failed = false;

    auto times = detect ([&] (juce::int64 start, int count, float* out)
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
    return { true, std::move (times) };
}

} // namespace label::transients
