#include "dsp/Loudness.h"

namespace label
{

void LoudnessMeter::prepare (double sampleRate, int maxBlockSize)
{
    meter.prepare (sampleRate > 0 ? sampleRate : 48000.0, 2, juce::jmax (64, maxBlockSize));
    blocksAtReset = blocksMeasured.load();
}

void LoudnessMeter::process (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels <= 0 || numSamples <= 0)
        return;

    meter.process (channels, juce::jmin (numChannels, 2), numSamples);
    blocksMeasured.fetch_add (1, std::memory_order_release);
}

void LoudnessMeter::reset()
{
    // Tracktion starts again at the beginning of its next block. A block already under way
    // may still publish the old readings once (a few milliseconds), then the new start shows.
    meter.requestReset();
    blocksAtReset = blocksMeasured.load (std::memory_order_acquire);
}

std::optional<te::LoudnessMeter::Readings> LoudnessMeter::readings() const
{
    if (blocksMeasured.load (std::memory_order_acquire) == blocksAtReset)
        return {}; // nothing measured since prepare() or reset()

    return meter.getReadings();
}

namespace
{
    std::optional<double> audible (bool valid, float lufs)
    {
        if (! valid || lufs < LoudnessMeter::absoluteGate)
            return {};
        return (double) lufs;
    }
}

std::optional<double> LoudnessMeter::momentary() const
{
    const auto r = readings();
    return r ? audible (r->momentaryValid, r->momentaryLufs) : std::nullopt;
}

std::optional<double> LoudnessMeter::shortTerm() const
{
    const auto r = readings();
    return r ? audible (r->shortTermValid, r->shortTermLufs) : std::nullopt;
}

std::optional<double> LoudnessMeter::integrated() const
{
    const auto r = readings();
    return r ? audible (r->integratedValid, r->integratedLufs) : std::nullopt;
}

std::optional<double> LoudnessMeter::truePeak() const
{
    const auto r = readings();
    if (! r || r->truePeakDb <= te::LoudnessMeter::silenceFloorDb)
        return {};
    return (double) r->truePeakDb;
}

} // namespace label
