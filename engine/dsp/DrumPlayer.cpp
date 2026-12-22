#include "dsp/DrumPlayer.h"

namespace label::drums
{

namespace
{
    /** Long enough not to click, short enough to sound immediate. */
    constexpr double chokeSeconds = 0.005, releaseSeconds = 0.03;

    /** Between recorded frames: a cubic through the four around the position. */
    float between (const float* data, int length, int index, float t) noexcept
    {
        const auto at = [=] (int i) { return i >= 0 && i < length ? data[i] : 0.0f; };
        const auto a = at (index - 1), b = at (index), c = at (index + 1), d = at (index + 2);
        const auto c1 = 0.5f * (c - a);
        const auto c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
        const auto c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }
}

Player::Player() = default;

void Player::prepare (double sampleRate)
{
    rate = sampleRate > 0 ? sampleRate : 44100.0;
    voices.fill ({});
    hits = 0;
    stopAsked = clearAsked = false;
    current = published.load();

    // Nothing sounds, so only the newest kit is needed.
    if (kits.size() > 1)
        kits.erase (kits.begin(), kits.end() - 1);
    oldestInUse = generations;
}

void Player::setKit (std::unique_ptr<Kit> kit)
{
    jassert (kit != nullptr);
    kit->generation = ++generations;
    kit->padOfNote.fill (-1);
    for (size_t i = 0; i < kit->pads.size(); ++i)
        if (const auto note = kit->pads[i].note; juce::isPositiveAndBelow (note, 128))
            kit->padOfNote[(size_t) note] = (int) i;

    published.store (kit.get(), std::memory_order_release);
    kits.push_back (std::move (kit));

    // The newest is always kept: the audio thread may take it up at any moment.
    const auto inUse = oldestInUse.load (std::memory_order_acquire);
    while (kits.size() > 1 && kits.front()->generation < inUse)
        kits.erase (kits.begin());
}

void Player::beginBlock() noexcept
{
    current = published.load (std::memory_order_acquire);

    if (clearAsked.exchange (false, std::memory_order_acq_rel))
        voices.fill ({});

    if (stopAsked.exchange (false, std::memory_order_acq_rel))
        fadeAll();
}

void Player::endBlock() noexcept
{
    auto oldest = current != nullptr ? current->generation : 0;
    for (const auto& v : voices)
        if (v.sample != nullptr)
            oldest = juce::jmin (oldest, v.generation);
    oldestInUse.store (oldest, std::memory_order_release);
}

void Player::fadeOut (Voice& v, double seconds) noexcept
{
    // Never slower than a fade already under way.
    v.fadeStep = juce::jmax (v.fadeStep, (float) (1.0 / juce::jmax (1.0, seconds * rate)));
}

Player::Voice& Player::voiceForHit() noexcept
{
    // At the limit, the oldest sound lets go (it fades, so it doesn't click) for the new hit.
    int sounding = 0;
    Voice* oldest = nullptr;
    for (auto& v : voices)
        if (v.sample != nullptr && v.fadeStep <= 0)
        {
            ++sounding;
            if (oldest == nullptr || v.age < oldest->age)
                oldest = &v;
        }

    if (sounding >= maxVoices)
        fadeOut (*oldest, chokeSeconds);

    // A free voice, else the fading one nearest its end.
    Voice* chosen = nullptr;
    for (auto& v : voices)
    {
        if (v.sample == nullptr)
            return v;
        if (v.fadeStep > 0 && (chosen == nullptr || v.fade < chosen->fade))
            chosen = &v;
    }

    return *chosen; // there is one: at most maxVoices sound without fading, and there are more
}

void Player::noteOn (int note, float velocity, float extraSemitones) noexcept
{
    if (current == nullptr || ! juce::isPositiveAndBelow (note, 128))
        return;

    const auto index = current->padOfNote[(size_t) note];
    if (index < 0)
        return;

    const auto& pad = current->pads[(size_t) index];

    // The rest of its choke group stops (a closed hi-hat ends the open one), its own last hit too.
    if (pad.choke > 0)
        for (auto& v : voices)
            if (v.sample != nullptr && v.choke == pad.choke)
                fadeOut (v, chokeSeconds);

    if (pad.sample == nullptr || pad.sample->length() == 0)
        return;

    auto* voice = &voiceForHit();
    const auto level = pad.gain * velocity * velocity; // the usual curve: half velocity is -12 dB
    *voice = {};
    voice->sample = pad.sample.get();
    voice->generation = current->generation;
    voice->speed = std::exp2 ((double) (pad.semitones + extraSemitones) / 12.0);
    voice->left = level * juce::jmin (1.0f, 1.0f - pad.pan);
    voice->right = level * juce::jmin (1.0f, 1.0f + pad.pan);
    voice->decay = pad.decaySeconds > 0 ? (float) std::exp (std::log (0.001) / (pad.decaySeconds * rate)) : 1.0f;
    voice->note = note;
    voice->choke = pad.choke;
    voice->oneShot = pad.oneShot;
    voice->age = ++hits;
}

void Player::noteOff (int note) noexcept
{
    for (auto& v : voices)
        if (v.sample != nullptr && v.note == note && ! v.oneShot)
            fadeOut (v, releaseSeconds);
}

void Player::releaseAll() noexcept
{
    for (auto& v : voices)
        if (v.sample != nullptr && ! v.oneShot)
            fadeOut (v, releaseSeconds);
}

void Player::fadeAll() noexcept
{
    for (auto& v : voices)
        if (v.sample != nullptr)
            fadeOut (v, chokeSeconds);
}

void Player::render (float* left, float* right, int count) noexcept
{
    for (auto& v : voices)
    {
        if (v.sample == nullptr)
            continue;

        const auto length = v.sample->length();
        const auto* l = v.sample->left.data();
        const auto* r = v.sample->right.data();
        const bool asRecorded = v.speed == 1.0;

        for (int i = 0; i < count; ++i)
        {
            const auto index = (int) v.position;

            if (index >= length || v.fade <= 0.0f || v.level < 1.0e-5f)
            {
                v.sample = nullptr;
                break;
            }

            const auto gain = v.fade * v.level;
            const auto t = (float) (v.position - index);
            left[i] += gain * v.left * (asRecorded ? l[index] : between (l, length, index, t));
            right[i] += gain * v.right * (asRecorded ? r[index] : between (r, length, index, t));

            v.position += v.speed;
            v.level *= v.decay;
            v.fade -= v.fadeStep;
        }
    }
}

int Player::soundingVoices() const noexcept
{
    int n = 0;
    for (const auto& v : voices)
        n += v.sample != nullptr ? 1 : 0;
    return n;
}

} // namespace label::drums
