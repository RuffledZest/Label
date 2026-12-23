#include "dsp/SamplePlayer.h"

namespace label::sampler
{

namespace
{
    constexpr double cutSeconds = 0.005;        // a note cut short: no click, still immediate
    constexpr double edgeSeconds = 0.003;       // where a part of a recording starts or ends in the middle of a wave
    constexpr double crossfadeSeconds = 0.010;
    constexpr float silent = 1.0e-4f;

    /** Between recorded frames: a cubic through the four around the position. */
    float between (const std::vector<float>& data, double position) noexcept
    {
        const auto index = (int) position;
        const auto t = (float) (position - index);
        const auto length = (int) data.size();
        const auto at = [&] (int i) { return i >= 0 && i < length ? data[(size_t) i] : 0.0f; };
        const auto b = at (index);
        if (t == 0.0f)
            return b;

        const auto a = at (index - 1), c = at (index + 1), d = at (index + 2);
        const auto c1 = 0.5f * (c - a);
        const auto c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
        const auto c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }

    /** The same, for the frames that lead into a loop: before the recording's first frame it goes on
        as its mirror image, turned over, which joins it without a step or a corner. */
    float leadingIn (const std::vector<float>& data, double position) noexcept
    {
        return position >= 0 ? between (data, position) : 2.0f * data.front() - between (data, -position);
    }

    /** What to multiply by each frame to fall 60 dB in this time (0: at once, but not in one step). */
    float fallFactor (float seconds, double rate) noexcept
    {
        return (float) std::exp (std::log (0.001) / juce::jmax (edgeSeconds * rate, (double) seconds * rate));
    }
}

std::unique_ptr<Sound> prepared (std::shared_ptr<const drums::Sample> sample, int root, int start, int end,
                                 int loopStart, int loopEnd, bool oneShot, double sampleRate)
{
    auto s = std::make_unique<Sound>();
    const auto length = sample != nullptr ? sample->length() : 0;
    s->root = juce::jlimit (0, 127, root);
    s->start = juce::jlimit (0, juce::jmax (0, length - 1), start);
    s->end = end <= s->start ? length : juce::jmin (end, length);
    s->oneShot = oneShot;
    s->sample = std::move (sample);

    // A loop inside the part that plays, long enough to be one (a single wave of a high note).
    if (loopEnd > loopStart && ! oneShot)
    {
        const auto from = juce::jlimit (s->start, juce::jmax (s->start, s->end - 1), loopStart);
        const auto to = juce::jmin (loopEnd, s->end);

        if (to - from >= 16)
        {
            s->loopStart = from;
            s->loopEnd = to;
            s->crossfade = juce::jmin ((int) (crossfadeSeconds * sampleRate), (to - from) / 2, from);

            // Too little before it to blend with (a loop from the first frame): a short blend with
            // leadingIn's mirror image. Not for a loop of a wave or two, which it would change.
            if (const auto least = (int) (edgeSeconds * sampleRate); s->crossfade < least && to - from > 16 * least)
                s->crossfade = least;
        }
    }

    return s;
}

void Player::prepare (double sampleRate)
{
    rate = sampleRate > 0 ? sampleRate : 44100.0;
    voices.fill ({});
    notes = 0;
    bendAmount = 0;
    pedalDown = false;
    stopAsked = clearAsked = false;
    sounds.forgetOld();
    current = sounds.newest();
}

void Player::beginBlock (const Shape& s) noexcept
{
    current = sounds.newest();

    if (clearAsked.exchange (false, std::memory_order_acq_rel))
        voices.fill ({});
    if (stopAsked.exchange (false, std::memory_order_acq_rel))
        fadeAll();

    shape = s;
    attackStep = (float) (1.0 / juce::jmax (1.0, shape.attack * rate));
    decayFactor = fallFactor (shape.decay, rate);
    releaseFactor = fallFactor (shape.release, rate);
    tune();
}

void Player::endBlock() noexcept
{
    auto oldest = current != nullptr ? current->generation : 0;
    for (const auto& v : voices)
        if (v.sound != nullptr)
            oldest = juce::jmin (oldest, v.sound->generation);
    sounds.stillReading (oldest);
}

double Player::speedOf (const Voice& v) const noexcept
{
    return std::exp2 ((v.note - v.sound->root + shape.semitones + bendAmount * bendRange) / 12.0);
}

void Player::tune() noexcept
{
    for (auto& v : voices)
        if (v.sound != nullptr)
            v.speed = speedOf (v);
}

void Player::fadeOut (Voice& v) noexcept
{
    v.fadeStep = juce::jmax (v.fadeStep, (float) (1.0 / juce::jmax (1.0, cutSeconds * rate)));
}

Player::Voice& Player::voiceForNote() noexcept
{
    // At the limit the quietest note that was let go of makes room, else the oldest.
    int sounding = 0;
    Voice* cut = nullptr;
    const auto before = [] (const Voice& a, const Voice& b)
    {
        const bool aOver = a.stage == Stage::release, bOver = b.stage == Stage::release;
        if (aOver != bOver)
            return aOver;
        return aOver ? a.level * a.gain < b.level * b.gain : a.age < b.age;
    };

    for (auto& v : voices)
        if (v.sound != nullptr && v.fadeStep <= 0)
        {
            ++sounding;
            if (cut == nullptr || before (v, *cut))
                cut = &v;
        }

    if (sounding >= maxVoices)
        fadeOut (*cut);

    Voice* chosen = nullptr;
    for (auto& v : voices)
    {
        if (v.sound == nullptr)
            return v;
        if (v.fadeStep > 0 && (chosen == nullptr || v.fade < chosen->fade))
            chosen = &v;
    }

    return *chosen; // there is one: at most maxVoices sound without fading, and there are more
}

void Player::noteOn (int note, float velocity) noexcept
{
    if (current == nullptr || current->sample == nullptr || current->end <= current->start)
        return;

    auto& v = voiceForNote();
    v = {};
    v.sound = current;
    v.position = current->start;
    v.entry = current->start > 0 ? 0.0f : 1.0f; // from the middle of the recording: no click
    v.gain = velocity * velocity;   // the usual curve: half velocity is -12 dB
    v.note = note;
    v.age = ++notes;
    v.speed = speedOf (v);
}

void Player::noteOff (int note) noexcept
{
    for (auto& v : voices)
        if (v.sound != nullptr && v.note == note && v.stage != Stage::release && ! v.sound->oneShot)
        {
            if (pedalDown)
                v.pedalled = true;
            else
                v.stage = Stage::release;
        }
}

void Player::pedal (bool down) noexcept
{
    pedalDown = down;
    if (down)
        return;

    for (auto& v : voices)
        if (v.sound != nullptr && v.pedalled)
        {
            v.pedalled = false;
            v.stage = Stage::release;
        }
}

void Player::releaseAll() noexcept
{
    pedalDown = false;
    for (auto& v : voices)
        if (v.sound != nullptr && ! v.sound->oneShot)
            v.stage = Stage::release;
}

void Player::fadeAll() noexcept
{
    pedalDown = false;
    for (auto& v : voices)
        if (v.sound != nullptr)
            fadeOut (v);
}

void Player::jumped() noexcept
{
    releaseAll();
    for (auto& v : voices)
        if (v.sound != nullptr && v.sound->oneShot)
            fadeOut (v);
    bend (0);
}

void Player::render (float* left, float* right, int count) noexcept
{
    const auto edge = edgeSeconds * rate;
    const auto entryStep = (float) (1.0 / juce::jmax (1.0, edge));

    for (auto& v : voices)
    {
        if (v.sound == nullptr)
            continue;

        const auto& s = *v.sound;
        const auto& l = s.sample->left;
        const auto& r = s.sample->right;
        const bool loops = s.loopEnd > s.loopStart;
        const auto loopLength = s.loopEnd - s.loopStart;
        const bool cutEnd = s.end < s.sample->length();

        for (int i = 0; i < count; ++i)
        {
            if (loops)
                while (v.position >= s.loopEnd)
                    v.position -= loopLength;

            if (v.position >= s.end || v.fade <= 0.0f || (v.stage != Stage::attack && v.level < silent && shape.sustain * (v.stage == Stage::hold ? 1.0f : 0.0f) < silent))
            {
                v.sound = nullptr;
                break;
            }

            switch (v.stage)
            {
                case Stage::attack:
                    v.level += attackStep;
                    if (v.level >= 1.0f)
                    {
                        v.level = 1.0f;
                        v.stage = Stage::hold;
                    }
                    break;
                case Stage::hold:       v.level = shape.sustain + (v.level - shape.sustain) * decayFactor; break;
                case Stage::release:    v.level *= releaseFactor; break;
            }

            auto a = between (l, v.position), b = between (r, v.position);

            // The loop's last frames blend into the ones before its start, so going round is smooth.
            if (loops && s.crossfade > 0 && v.position > s.loopEnd - s.crossfade)
            {
                const auto t = (float) ((v.position - (s.loopEnd - s.crossfade)) / s.crossfade);
                a += t * (leadingIn (l, v.position - loopLength) - a);
                b += t * (leadingIn (r, v.position - loopLength) - b);
            }

            auto gain = v.gain * v.level * v.fade;
            if (v.entry < 1.0f)
            {
                gain *= v.entry;
                v.entry += entryStep;
            }
            if (cutEnd && ! loops && v.position > s.end - edge * v.speed)
                gain *= (float) ((s.end - v.position) / (edge * v.speed));

            left[i] += gain * a;
            right[i] += gain * b;
            v.position += v.speed;
            v.fade -= v.fadeStep;
        }
    }
}

int Player::soundingVoices() const noexcept
{
    int n = 0;
    for (const auto& v : voices)
        n += v.sound != nullptr ? 1 : 0;
    return n;
}

} // namespace label::sampler
