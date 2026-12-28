#pragma once

#include <juce_core/juce_core.h>

#include <cmath>

/** Small parts the modelled instruments share (dsp/PluckedStrings, dsp/Flutes). All of it is safe on
    the audio thread: plain numbers, nothing allocated. */
namespace label::model
{

constexpr double twoPi = juce::MathConstants<double>::twoPi;

inline double hzOf (double note) { return 440.0 * std::exp2 ((note - 69.0) / 12.0); }

/** White noise at a level of 1 (RMS), the same every time from the same seed: exports always match. */
struct Noise
{
    juce::uint32 state = 1;
    void seed (juce::uint32 s) { state = s * 2654435761u + 12345u; if (state == 0) state = 1; }
    double next()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return ((double) state / 2147483648.0 - 1.0) * 1.7320508;
    }
};

/** A second-order filter whose pitch may change while it runs (Zavalishin's state-variable form).
    `band` is 1 at its centre. */
struct Filter
{
    double g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0, low = 0, band = 0, high = 0;

    void set (double hz, double q, double sampleRate)
    {
        g = std::tan (juce::MathConstants<double>::pi * juce::jlimit (5.0, sampleRate * 0.45, hz) / sampleRate);
        k = 1.0 / q;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void clear() { s1 = s2 = low = band = high = 0; }

    void run (double x)
    {
        x += 1.0e-15; // far below hearing: fed only silence, it would crawl through numbers too small to be quick
        const auto v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0 * v1 - s1;
        s2 = 2.0 * v2 - s2;
        low = v2;
        band = k * v1;
        high = x - k * v1 - v2;
    }
};

/** Follows a value, reaching 63% of a step after `seconds`. */
struct Glide
{
    double value = 0, step = 1;
    void set (double seconds, double sampleRate) { step = 1.0 - std::exp (-1.0 / (seconds * sampleRate)); }
    double next (double target) { return value += step * (target - value); }
};

/** Slow random movement at a level of 1 (RMS): noise with all but its slowest changes taken out, twice
    over: once leaves enough of the quick ones to be heard as hiss on the tone it moves. */
struct Drift
{
    double first = 0, value = 0, step = 0, gain = 1;
    void set (double hz, double sampleRate)
    {
        step = 1.0 - std::exp (-twoPi * hz / sampleRate);
        const auto r2 = juce::square (1.0 - step);
        gain = std::sqrt (juce::square (1.0 - r2) * (1.0 - r2) / (1.0 + r2)) / juce::square (step);
    }
    void clear() { first = value = 0; }
    double next (Noise& noise)
    {
        first += step * (noise.next() - first);
        value += step * (first - value);
        return value * gain;
    }
};

} // namespace label::model
