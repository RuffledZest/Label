#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace label::vocal
{

/** Clean conversion between sample rates: windowed-sinc interpolation at any position in a sound.
    It has no state and no delay: what an output sample gets depends only on its position.

    Making one builds a table (allocates, takes a few ms); reading through it does neither, so the
    audio thread may, with one made before. */
class SincResampler
{
public:
    /** `step` is how many input samples one output sample moves on. Above 1 (to a lower rate) it also
        filters out what the lower rate can't hold, which would come back as lower tones. */
    explicit SincResampler (double step)
        : cutoff (1.0 / std::max (1.0, step)),
          half (std::min (256, (int) std::ceil (32.0 / cutoff))),
          table ((size_t) ((phases + 1) * 2 * half))
    {
        constexpr double beta = 9.0; // Kaiser window: about 90 dB
        const auto scale = 1.0 / besselI0 (beta);

        for (int phase = 0; phase <= phases; ++phase)
        {
            auto* row = table.data() + phase * 2 * half;
            double sum = 0.0;

            for (int tap = 0; tap < 2 * half; ++tap)
            {
                const auto distance = tap - (half - 1) - phase / (double) phases;
                const auto x = std::numbers::pi * cutoff * distance;
                const auto w = distance / half;
                const auto value = (std::abs (x) < 1.0e-9 ? 1.0 : std::sin (x) / x)
                                    * besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - w * w))) * scale;
                row[tap] = (float) value;
                sum += value;
            }

            for (int tap = 0; tap < 2 * half; ++tap)
                row[tap] = (float) (row[tap] / sum); // the same level at every phase
        }
    }

    /** The sound at `position` (samples into `in`); it's silent before its start and after its end. */
    float at (const float* in, int length, double position) const noexcept
    {
        const auto whole = std::floor (position);

        if (whole < -half || whole > (double) length + half)
            return 0.0f;

        const auto exact = (position - whole) * phases;
        const auto phase = std::min (phases - 1, (int) exact);
        const auto between = (float) (exact - phase);
        const auto* a = table.data() + phase * 2 * half;
        const auto* b = a + 2 * half;
        const auto first = (int) whole - (half - 1);
        auto tap = std::max (0, -first);
        const auto end = std::min (2 * half, length - first);

        float sumA[8] = {}, sumB[8] = {}; // in lanes, for the compiler to vectorise

        for (; tap + 8 <= end; tap += 8)
        {
            for (int i = 0; i < 8; ++i)
                sumA[i] += in[first + tap + i] * a[tap + i];

            for (int i = 0; i < 8; ++i)
                sumB[i] += in[first + tap + i] * b[tap + i];
        }

        for (; tap < end; ++tap)
        {
            sumA[0] += in[first + tap] * a[tap];
            sumB[0] += in[first + tap] * b[tap];
        }

        float totalA = 0.0f, totalB = 0.0f;

        for (int i = 0; i < 8; ++i)
        {
            totalA += sumA[i];
            totalB += sumB[i];
        }

        return totalA + between * (totalB - totalA);
    }

    /** A whole sound from one rate to another. Allocates: not for the audio thread. */
    static std::vector<float> convert (const float* in, int length, double fromRate, double toRate)
    {
        const auto step = fromRate / toRate;
        const SincResampler resampler (step);
        std::vector<float> out ((size_t) std::max (0, (int) std::floor (length / step)));

        for (size_t i = 0; i < out.size(); ++i)
            out[i] = resampler.at (in, length, (double) i * step);

        return out;
    }

private:
    static constexpr int phases = 512;

    static double besselI0 (double x)
    {
        double sum = 1.0, term = 1.0;

        for (int k = 1; k < 50; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }

        return sum;
    }

    const double cutoff;
    const int half;             // taps on each side
    std::vector<float> table;   // a row of 2 * half taps per phase
};

} // namespace label::vocal
