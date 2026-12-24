#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>

namespace label
{

/** How far an effect turned the sound down, for the meter on its card: the audio thread notes each
    block's lowest gain, the window takes the lowest since it last looked. No locks. */
class GainReduction
{
public:
    virtual ~GainReduction() = default;

    /** In dB, 0 or below; starts again from 0. */
    float takeReductionDb() noexcept
    {
        return juce::Decibels::gainToDecibels (lowest.exchange (1.0f, std::memory_order_relaxed), -100.0f);
    }

protected:
    void noteGain (float gain) noexcept
    {
        auto seen = lowest.load (std::memory_order_relaxed);
        while (gain < seen && ! lowest.compare_exchange_weak (seen, gain, std::memory_order_relaxed)) {}
    }

private:
    std::atomic<float> lowest { 1.0f };
};

} // namespace label
