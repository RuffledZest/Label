#include "dsp/Spectrum.h"

namespace label
{

namespace
{
    constexpr double lowestHz = 20.0, highestHz = 20000.0;
    constexpr int listenForBlocks = 400;    // half a second at the smallest usual blocks, a few seconds at others

    double edgeHz (double band) noexcept
    {
        return lowestHz * std::pow (highestHz / lowestHz, band / SpectrumTap::numBands);
    }
}

double SpectrumTap::bandHz (int band) noexcept    { return edgeHz (band + 0.5); }

void SpectrumTap::note (const juce::AudioBuffer<float>& buffer, int startSample, int numSamples) noexcept
{
    if (blocksToListen.load (std::memory_order_relaxed) <= 0 || buffer.getNumChannels() == 0)
        return;

    blocksToListen.fetch_sub (1, std::memory_order_relaxed);
    const auto* left = buffer.getReadPointer (0, startSample);
    const auto* right = buffer.getReadPointer (juce::jmin (1, buffer.getNumChannels() - 1), startSample);
    auto at = written.load (std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i, ++at)
        samples[at % (juce::uint32) fftSize].store (0.5f * (left[i] + right[i]), std::memory_order_relaxed);

    written.store (at, std::memory_order_release);
}

std::optional<std::vector<float>> SpectrumTap::take (double sampleRate)
{
    blocksToListen.store (listenForBlocks, std::memory_order_relaxed);
    const auto end = written.load (std::memory_order_acquire);

    if (end == lastTaken || sampleRate <= 0)
        return {};

    lastTaken = end;

    static juce::dsp::FFT fft (fftOrder);
    static juce::dsp::WindowingFunction<float> window ((size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> data ((size_t) fftSize * 2, 0.0f);

    for (int i = 0; i < fftSize; ++i)
        data[(size_t) i] = samples[(end + (juce::uint32) i) % (juce::uint32) fftSize].load (std::memory_order_relaxed);

    window.multiplyWithWindowingTable (data.data(), (size_t) fftSize);
    fft.performFrequencyOnlyForwardTransform (data.data(), true);

    // The loudest bin in each band; a band narrower than a bin (the bass) reads between its two.
    const auto lastBin = fftSize / 2 - 1;
    const auto binOf = [&] (double hz) { return hz * fftSize / sampleRate; };
    const auto between = [&] (double bin)
    {
        const auto low = juce::jlimit (0, lastBin - 1, (int) bin);
        const auto part = (float) juce::jlimit (0.0, 1.0, bin - low);
        return data[(size_t) low] * (1.0f - part) + data[(size_t) low + 1] * part;
    };

    std::vector<float> bands;
    bands.reserve ((size_t) numBands);

    for (int band = 0; band < numBands; ++band)
    {
        const auto from = binOf (edgeHz (band)), to = binOf (edgeHz (band + 1));
        auto level = from >= lastBin ? 0.0f : juce::jmax (between (from), between (to));

        for (int bin = (int) std::ceil (from); bin < juce::jmin ((double) lastBin, to); ++bin)
            level = juce::jmax (level, data[(size_t) bin]);

        // A full-scale sine leaves a quarter of the size in its bin: half for the window, half per side.
        bands.push_back (juce::Decibels::gainToDecibels (level * 4.0f / (float) fftSize, floorDb));
    }

    return bands;
}

void EqEffect::applyToBuffer (const te::PluginRenderContext& context)
{
    te::EqualiserPlugin::applyToBuffer (context);

    if (context.destBuffer != nullptr)
        spectrum.note (*context.destBuffer, context.bufferStartSample, context.bufferNumSamples);
}

} // namespace label
