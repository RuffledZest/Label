#include "dsp/Loudness.h"

namespace label
{

void LoudnessMeter::prepare (double sampleRate, int maxBlockSize)
{
    meter.prepare (sampleRate > 0 ? sampleRate : 48000.0, 2, juce::jmax (64, maxBlockSize));
    resetsApplied.store (resetsWanted.load()); // prepare() starts from nothing anyway
}

void LoudnessMeter::process (const float* const* channels, int numChannels, int numSamples) noexcept
{
    if (channels == nullptr || numChannels <= 0 || numSamples <= 0)
        return;

    // A reset asked for since the last block: Tracktion applies it as this block starts (and
    // publishes empty readings then); only after that may the message thread read again.
    const auto wanted = resetsWanted.load (std::memory_order_acquire);
    const auto resetting = wanted != resetsApplied.load (std::memory_order_relaxed);

    if (resetting)
        meter.requestReset();

    meter.process (channels, juce::jmin (numChannels, 2), numSamples);

    if (resetting)
        resetsApplied.store (wanted, std::memory_order_release);
}

void LoudnessMeter::reset()
{
    resetsWanted.fetch_add (1, std::memory_order_release);
}

std::optional<te::LoudnessMeter::Readings> LoudnessMeter::readings() const
{
    // Until the audio thread has applied the last reset, what Tracktion publishes is from before it.
    if (resetsApplied.load (std::memory_order_acquire) != resetsWanted.load (std::memory_order_acquire))
        return {};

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
