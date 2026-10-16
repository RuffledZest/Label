#include "dsp/TestTone.h"

namespace label
{

void TestTone::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const auto sampleRate = device->getCurrentSampleRate();
    phase = 0.0;
    phaseDelta = juce::MathConstants<double>::twoPi * frequencyHz / sampleRate;
    gain.reset (sampleRate, 0.01);
    gain.setCurrentAndTargetValue (0.0f);
}

void TestTone::audioDeviceStopped()
{
    peak.store (0.0f, std::memory_order_relaxed);
}

void TestTone::audioDeviceIOCallbackWithContext (const float* const*,
                                                 int,
                                                 float* const* outputChannelData,
                                                 int numOutputChannels,
                                                 int numSamples,
                                                 const juce::AudioIODeviceCallbackContext&)
{
    gain.setTargetValue (isEnabled() ? levelGain : 0.0f);

    float blockPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const auto sample = (float) std::sin (phase) * gain.getNextValue();
        phase += phaseDelta;

        if (phase >= juce::MathConstants<double>::twoPi)
            phase -= juce::MathConstants<double>::twoPi;

        for (int ch = 0; ch < numOutputChannels; ++ch)
            if (auto* out = outputChannelData[ch])
                out[i] = sample;

        blockPeak = std::max (blockPeak, std::abs (sample));
    }

    // Keep the largest peak until the UI collects it (lock-free "max" update).
    auto previous = peak.load (std::memory_order_relaxed);
    while (blockPeak > previous && ! peak.compare_exchange_weak (previous, blockPeak, std::memory_order_relaxed))
    {
    }
}

} // namespace label
