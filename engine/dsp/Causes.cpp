#include "dsp/Causes.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace label::causes
{

const std::vector<Range>& ranges()
{
    static const std::vector<Range> all { { "boom", 40, 150 }, { "mud", 150, 450 }, { "honk", 450, 1200 },
                                          { "harsh", 2000, 5000 }, { "sharp", 5000, 10000 } };
    return all;
}

namespace
{
    double decibels (double power)    { return power > 0 ? std::max (silence, 10.0 * std::log10 (power)) : silence; }

    /** How far the sum falls without a track, from the two powers. */
    double drop (double with, double without)
    {
        if (with <= 0 && without <= 0)
            return 0;
        return juce::jlimit (-most, most, 10.0 * std::log10 (std::max (with, 1.0e-20) / std::max (without, 1.0e-20)));
    }
}

std::optional<Report> find (const std::vector<Source>& sources, juce::int64 length, double sampleRate,
                            const std::function<bool()>& shouldStop)
{
    constexpr int order = 12, size = 1 << order, hop = size / 2, channels = 2;
    const auto count = sources.size();
    const auto& wanted = ranges();

    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size);
    juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), (size_t) size, juce::dsp::WindowingFunction<float>::hann, false);

    // Each bin's range, -1 for none.
    std::vector<int> rangeOf ((size_t) hop, -1);
    for (int bin = 1; bin < hop; ++bin)
        for (size_t r = 0; r < wanted.size(); ++r)
            if (const auto hz = bin * sampleRate / size; hz >= wanted[r].low && hz < wanted[r].high)
                rangeOf[(size_t) bin] = (int) r;

    std::vector<double> power (wanted.size(), 0.0);
    std::vector<std::vector<double>> powerWithout (count, std::vector<double> (wanted.size(), 0.0));
    double peak = 0;
    juce::int64 peakAt = 0;
    std::vector<double> peakWithout (count, 0.0);

    // A window's worth of each track, moved along by half a window at a time.
    std::vector<juce::AudioBuffer<float>> held (count, juce::AudioBuffer<float> (channels, size));
    for (auto& h : held)
        h.clear();
    juce::AudioBuffer<float> next (channels, hop);
    std::vector<std::vector<std::complex<float>>> spectra (count, std::vector<std::complex<float>> ((size_t) hop));
    std::vector<float> work ((size_t) size * 2);
    juce::int64 frames = 0;

    // The first window starts half before the song and the last ends past it: every sample counts the same.
    for (juce::int64 start = 0; start < length + hop; start += hop)
    {
        if (shouldStop && shouldStop())
            return {};

        const auto fresh = (int) juce::jlimit ((juce::int64) 0, (juce::int64) hop, length - start);
        for (size_t i = 0; i < count; ++i)
        {
            next.clear();
            if (fresh > 0)
                sources[i] (next, start);
            for (int ch = 0; ch < channels; ++ch)
            {
                auto* h = held[i].getWritePointer (ch);
                std::copy (h + hop, h + size, h);
                std::copy_n (next.getReadPointer (ch), hop, h + hop);
                std::fill (h + hop + fresh, h + size, 0.0f);
            }
        }

        for (int ch = 0; ch < channels; ++ch)
        {
            for (int n = 0; n < fresh; ++n)
            {
                double sum = 0;
                for (size_t i = 0; i < count; ++i)
                    sum += held[i].getSample (ch, hop + n);
                if (std::abs (sum) > peak)
                {
                    peak = std::abs (sum);
                    peakAt = start + n;
                }
                for (size_t i = 0; i < count; ++i)
                    peakWithout[i] = std::max (peakWithout[i], std::abs (sum - held[i].getSample (ch, hop + n)));
            }

            for (size_t i = 0; i < count; ++i)
            {
                std::fill (work.begin(), work.end(), 0.0f);
                for (int n = 0; n < size; ++n)
                    work[(size_t) n] = held[i].getSample (ch, n) * window[(size_t) n];
                fft.performRealOnlyForwardTransform (work.data(), true);
                for (int bin = 0; bin < hop; ++bin)
                    spectra[i][(size_t) bin] = { work[(size_t) bin * 2], work[(size_t) bin * 2 + 1] };
            }

            for (int bin = 1; bin < hop; ++bin)
            {
                const auto r = rangeOf[(size_t) bin];
                if (r < 0)
                    continue;
                std::complex<double> sum;
                for (size_t i = 0; i < count; ++i)
                    sum += std::complex<double> (spectra[i][(size_t) bin]);
                power[(size_t) r] += std::norm (sum);
                for (size_t i = 0; i < count; ++i)
                    powerWithout[i][(size_t) r] += std::norm (sum - std::complex<double> (spectra[i][(size_t) bin]));
            }
        }
        ++frames;
    }

    // As a sine's level: a full-scale sine in both channels reads about 0 dB.
    double windowPower = 0;
    for (const auto w : window)
        windowPower += (double) w * w;
    const auto scale = 4.0 / ((double) size * windowPower * channels * (double) std::max<juce::int64> (1, frames));

    Report report;
    report.peak.db = decibels (peak * peak);
    report.peakSeconds = (double) peakAt / sampleRate;
    for (size_t i = 0; i < count; ++i)
        report.peak.without.push_back (drop (peak * peak, peakWithout[i] * peakWithout[i]));

    for (size_t r = 0; r < wanted.size(); ++r)
    {
        Finding f;
        f.db = decibels (power[r] * scale);
        for (size_t i = 0; i < count; ++i)
            f.without.push_back (f.db <= silence ? 0.0 : drop (power[r], powerWithout[i][r]));
        report.ranges.push_back (std::move (f));
    }
    return report;
}

} // namespace label::causes
