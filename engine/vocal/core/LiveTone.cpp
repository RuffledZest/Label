#include "vocal/core/LiveTone.h"
#include <cmath>

namespace label::vocal
{

namespace
{
    constexpr int maxSources = 32;
    std::array<std::atomic<uint32_t>, maxSources> liveSources {};   // 0 = empty slot

    constexpr double attackSeconds = 0.015;   // as the audition tone (VocalRenderer::auditionTone)
    constexpr double releaseSeconds = 0.08;
    constexpr double loudness = 0.12;
}

void LiveTone::setLiveSources (const std::vector<uint32_t>& sources)
{
    for (size_t i = 0; i < liveSources.size(); ++i)
        liveSources[i].store (i < sources.size() ? sources[i] : 0, std::memory_order_relaxed);
}

bool LiveTone::isLiveSource (uint32_t source) noexcept
{
    if (source == 0)
        return false;

    for (auto& s : liveSources)
        if (s.load (std::memory_order_relaxed) == source)
            return true;

    return false;
}

void LiveTone::noteOn (int pitch, float velocity) noexcept
{
    // The same pitch again restarts its voice; otherwise a free one, else the oldest.
    Voice* chosen = nullptr;
    for (auto& v : voices)
        if (v.pitch == pitch)
            chosen = &v;

    if (chosen == nullptr)
        for (auto& v : voices)
            if (v.pitch < 0)
            {
                chosen = &v;
                break;
            }

    if (chosen == nullptr)
    {
        chosen = &voices[0];
        for (auto& v : voices)
            if (v.age < chosen->age)
                chosen = &v;
    }

    if (chosen->pitch != pitch)
    {
        chosen->phase = 0;
        chosen->level = 0;
    }

    chosen->pitch = pitch;
    chosen->gain = 0.5 + 0.5 * juce::jlimit (0.0f, 1.0f, velocity);
    chosen->held = true;
    chosen->age = ++counter;
}

void LiveTone::noteOff (int pitch) noexcept
{
    for (auto& v : voices)
        if (v.pitch == pitch)
            v.held = false;
}

void LiveTone::allNotesOff() noexcept
{
    for (auto& v : voices)
        v.held = false;
}

int LiveTone::sounding() const noexcept
{
    int n = 0;
    for (auto& v : voices)
        n += v.pitch >= 0 ? 1 : 0;
    return n;
}

void LiveTone::render (juce::AudioBuffer<float>& buffer, int start, int count, double sampleRate) noexcept
{
    if (sampleRate <= 0 || count <= 0)
        return;

    const auto attackStep = 1.0 / (attackSeconds * sampleRate);
    const auto releaseStep = 1.0 / (releaseSeconds * sampleRate);
    const auto channels = buffer.getNumChannels();

    for (auto& v : voices)
    {
        if (v.pitch < 0)
            continue;

        const auto step = juce::MathConstants<double>::twoPi * 440.0 * std::pow (2.0, (v.pitch - 69) / 12.0) / sampleRate;

        for (int i = 0; i < count; ++i)
        {
            v.level = v.held ? std::min (1.0, v.level + attackStep) : std::max (0.0, v.level - releaseStep);
            const auto sample = (float) (loudness * v.gain * v.level
                                         * (std::sin (v.phase) + 0.3 * std::sin (2 * v.phase) + 0.1 * std::sin (3 * v.phase)));
            v.phase += step;
            if (v.phase > juce::MathConstants<double>::twoPi)
                v.phase -= juce::MathConstants<double>::twoPi;

            for (int c = 0; c < channels; ++c)
                buffer.addSample (c, start + i, sample);
        }

        if (! v.held && v.level <= 0.0)
            v.pitch = -1;   // faded out: free again
    }
}

} // namespace label::vocal
