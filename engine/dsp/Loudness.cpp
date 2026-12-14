#include "dsp/Loudness.h"

#include <cmath>

namespace label
{

namespace
{
    double loudnessOf (double power)    { return -0.691 + 10.0 * std::log10 (power); }
}

LoudnessMeter::LoudnessMeter()
{
    // True peak: a 48-tap low-pass for 4x oversampling (BS.1770-4 Annex 2 asks for at least
    // 4x with a filter of this order), a windowed sinc, each phase normalised to unity gain.
    for (int n = 0; n < taps; ++n)
    {
        const auto t = (n - (taps - 1) / 2.0) / phases;
        const auto sinc = t == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * t) / (juce::MathConstants<double>::pi * t);
        const auto window = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (n + 0.5) / taps); // Hann
        interpolator[(size_t) n] = (float) (sinc * window);
    }

    for (int p = 0; p < phases; ++p)
    {
        double sum = 0;
        for (int k = 0; k < tapsPerPhase; ++k)
            sum += interpolator[(size_t) (p + k * phases)];
        for (int k = 0; k < tapsPerPhase; ++k)
            interpolator[(size_t) (p + k * phases)] = (float) (interpolator[(size_t) (p + k * phases)] / sum);
    }

    prepare (48000.0);
}

void LoudnessMeter::prepare (double sampleRate)
{
    sampleRate = sampleRate > 0 ? sampleRate : 48000.0;

    // K-weighting (BS.1770-4): a high shelf (+4 dB above ~1.7 kHz, the head's effect) and a
    // high-pass (~38 Hz), designed for this sample rate as the standard's 48 kHz coefficients are.
    {
        const auto k = std::tan (juce::MathConstants<double>::pi * 1681.974450955533 / sampleRate);
        const auto q = 0.7071752369554196;
        const auto vh = std::pow (10.0, 3.999843853973347 / 20.0);
        const auto vb = std::pow (vh, 0.4996667741545416);
        const auto a0 = 1.0 + k / q + k * k;
        Biquad shelf;
        shelf.b0 = (vh + vb * k / q + k * k) / a0;
        shelf.b1 = 2.0 * (k * k - vh) / a0;
        shelf.b2 = (vh - vb * k / q + k * k) / a0;
        shelf.a1 = 2.0 * (k * k - 1.0) / a0;
        shelf.a2 = (1.0 - k / q + k * k) / a0;

        const auto kh = std::tan (juce::MathConstants<double>::pi * 38.13547087602444 / sampleRate);
        const auto qh = 0.5003270373238773;
        const auto ah = 1.0 + kh / qh + kh * kh;
        Biquad highPass;
        highPass.b0 = 1.0;
        highPass.b1 = -2.0;
        highPass.b2 = 1.0;
        highPass.a1 = 2.0 * (kh * kh - 1.0) / ah;
        highPass.a2 = (1.0 - kh / qh + kh * kh) / ah;

        for (auto& channel : kWeighting)
        {
            channel[0] = shelf;
            channel[1] = highPass;
        }
    }

    for (auto& h : history)
        h.fill (0.0f);
    historyPos = 0;
    blockPower = 0.0;
    blockFill = 0;
    blockLength = juce::jmax (1, juce::roundToInt (sampleRate / 10.0)); // 100 ms
    fifo.reset();
    peakSinceRead = 0.0f;
}

void LoudnessMeter::process (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels <= 0 || numSamples <= 0)
        return;

    const auto measured = juce::jmin (numChannels, 2);
    float peak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        double power = 0.0;

        for (int ch = 0; ch < measured; ++ch)
        {
            const auto x = channels[ch] != nullptr ? channels[ch][i] : 0.0f;
            auto& filters = kWeighting[(size_t) ch];
            const auto weighted = filters[1].run (filters[0].run ((double) x));
            power += weighted * weighted;

            // True peak: the sample itself and the three points between it and the one before.
            auto& h = history[(size_t) ch];
            h[(size_t) historyPos] = x;
            for (int p = 0; p < phases; ++p)
            {
                float y = 0.0f;
                for (int k = 0; k < tapsPerPhase; ++k)
                    y += interpolator[(size_t) (p + k * phases)] * h[(size_t) ((historyPos - k + tapsPerPhase) % tapsPerPhase)];
                peak = juce::jmax (peak, std::abs (y));
            }
            peak = juce::jmax (peak, std::abs (x));
        }

        historyPos = (historyPos + 1) % tapsPerPhase;
        blockPower += power;

        if (++blockFill >= blockLength)
        {
            // A full queue (the message thread stopped reading) drops blocks rather than wait.
            if (fifo.getFreeSpace() > 0)
            {
                const auto scope = fifo.write (1);
                if (scope.blockSize1 > 0)
                    blocks[(size_t) scope.startIndex1] = (float) (blockPower / blockLength);
                else if (scope.blockSize2 > 0)
                    blocks[(size_t) scope.startIndex2] = (float) (blockPower / blockLength);
            }

            blockPower = 0.0;
            blockFill = 0;
        }
    }

    // Keep the highest since the message thread last read it.
    auto seen = peakSinceRead.load (std::memory_order_relaxed);
    while (peak > seen && ! peakSinceRead.compare_exchange_weak (seen, peak, std::memory_order_relaxed))
    {
    }
}

void LoudnessMeter::update()
{
    truePeakGain = juce::jmax (truePeakGain, (double) peakSinceRead.exchange (0.0f));

    const auto ready = fifo.getNumReady();
    const auto scope = fifo.read (ready);

    auto take = [this] (int start, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            recent[(size_t) recentPos] = (double) blocks[(size_t) (start + i)];
            recentPos = (recentPos + 1) % (int) recent.size();
            recentCount = juce::jmin (recentCount + 1, (int) recent.size() + 1); // +1: past a full window

            // A 400 ms gating block ends with every 100 ms block (75% overlap).
            if (recentCount >= 4)
            {
                const auto power = windowPower (4);
                const auto loudness = loudnessOf (power);

                if (power > 0 && loudness >= absoluteGate)
                {
                    const auto bin = juce::jlimit (0, bins - 1, (int) std::floor ((loudness - absoluteGate) * 10.0));
                    binPower[(size_t) bin] += power;
                    ++binCount[(size_t) bin];
                }
            }
        }
    };

    take (scope.startIndex1, scope.blockSize1);
    take (scope.startIndex2, scope.blockSize2);
}

double LoudnessMeter::windowPower (int numBlocks) const
{
    const auto n = juce::jmin (numBlocks, juce::jmin (recentCount, (int) recent.size()));
    if (n <= 0)
        return 0.0;

    double sum = 0;
    for (int i = 1; i <= n; ++i)
        sum += recent[(size_t) ((recentPos - i + (int) recent.size()) % (int) recent.size())];
    return sum / n;
}

void LoudnessMeter::reset()
{
    std::fill (binPower.begin(), binPower.end(), 0.0);
    std::fill (binCount.begin(), binCount.end(), 0);
    truePeakGain = 0.0;
    peakSinceRead = 0.0f;
}

std::optional<double> LoudnessMeter::momentary() const
{
    if (recentCount < 4)
        return {};
    const auto power = windowPower (4);
    if (power <= 0 || loudnessOf (power) < absoluteGate)
        return {};
    return loudnessOf (power);
}

std::optional<double> LoudnessMeter::shortTerm() const
{
    if (recentCount < 4)
        return {};
    const auto power = windowPower (30);
    if (power <= 0 || loudnessOf (power) < absoluteGate)
        return {};
    return loudnessOf (power);
}

std::optional<double> LoudnessMeter::integrated() const
{
    // The absolute gate (-70 LUFS) is in the histogram already; then the relative gate: blocks
    // 10 LU under the loudness of everything above the absolute gate don't count.
    double power = 0;
    int count = 0;
    for (int b = 0; b < bins; ++b)
    {
        power += binPower[(size_t) b];
        count += binCount[(size_t) b];
    }

    if (count == 0)
        return {};

    const auto relativeGate = loudnessOf (power / count) - 10.0;
    double gatedPower = 0;
    int gatedCount = 0;

    for (int b = 0; b < bins; ++b)
    {
        if (binCount[(size_t) b] == 0)
            continue;
        if (loudnessOf (binPower[(size_t) b] / binCount[(size_t) b]) < relativeGate)
            continue;
        gatedPower += binPower[(size_t) b];
        gatedCount += binCount[(size_t) b];
    }

    if (gatedCount == 0)
        return {};
    return loudnessOf (gatedPower / gatedCount);
}

std::optional<double> LoudnessMeter::truePeak() const
{
    const auto now = juce::jmax (truePeakGain, (double) peakSinceRead.load());
    if (now <= 0.0)
        return {};
    return juce::Decibels::gainToDecibels (now, -200.0);
}

} // namespace label
