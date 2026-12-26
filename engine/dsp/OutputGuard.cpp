#include "dsp/OutputGuard.h"

#include <algorithm>
#include <cmath>

namespace label
{

namespace
{
    constexpr double fadeSeconds = 0.002, hotSeconds = 0.003;

    /** What each sample under the limit takes off the count: over it for less than a tenth of the
        time never adds up. (A sine 3 dB over the limit is above it half of the time.) */
    constexpr float drain = 0.1f;
}

void OutputGuard::prepare (double sampleRate) noexcept
{
    const auto rate = sampleRate > 0 ? sampleRate : 48000.0;
    fadeStep = (float) (1.0 / (fadeSeconds * rate));
    hotEnough = (float) (hotSeconds * rate);
    hot = 0.0f;
}

void OutputGuard::setEnabled (bool shouldBe) noexcept
{
    enabled.store (shouldBe, std::memory_order_relaxed);

    if (! shouldBe)
        turnOn();
}

void OutputGuard::process (float* const* channels, int numChannels, int numSamples) noexcept
{
    const auto guarding = enabled.load (std::memory_order_relaxed);
    auto silent = off.load (std::memory_order_acquire);

    for (int i = 0; i < numSamples; ++i)
    {
        if (guarding && ! silent)
        {
            auto over = false;

            for (int ch = 0; ch < numChannels; ++ch)
                if (channels[ch] != nullptr && ! (std::abs (channels[ch][i]) <= limit)) // NaN is over it too
                    over = true;

            hot = over ? hot + 1.0f : std::max (0.0f, hot - drain);

            if (hot >= hotEnough)
            {
                hot = 0.0f;
                silent = true;
                off.store (true, std::memory_order_release);
            }
        }

        if (silent)
            gain = std::max (0.0f, gain - fadeStep);
        else if (gain < 1.0f)
            gain = std::min (1.0f, gain + fadeStep);

        if (gain < 1.0f)
            for (int ch = 0; ch < numChannels; ++ch)
                if (channels[ch] != nullptr)
                    channels[ch][i] = gain > 0.0f ? channels[ch][i] * gain : 0.0f;
    }
}

} // namespace label
