#pragma once

#include <atomic>

namespace label
{

/** Turns the sound off when it suddenly gets far too loud: a plugin that goes wrong or a feedback
    loop can grow without end, and headphones play whatever they are sent.

    It listens to what goes to the audio device (never to exports), after everything else. Once
    the sound has been over limitDb for most of a few milliseconds, it fades to silence and stays
    silent until turnOn(). Loud mixes and single spikes don't count: a peak now and then drains
    away faster than it adds up.

    Threads: process() is the audio thread's (no allocation, locks or I/O); prepare() runs while
    no audio does; the rest is for any thread.
*/
class OutputGuard
{
public:
    /** 8 times full scale. Whatever is over full scale distorts already; music that is mixed too
        hot stays well under this. */
    static constexpr float limitDb = 18.0f;
    static constexpr float limit = 7.943282f;

    void prepare (double sampleRate) noexcept;

    /** Audio thread. Leaves the sound as it is, bit for bit, unless it has turned it off. */
    void process (float* const* channels, int numChannels, int numSamples) noexcept;

    /** Whether it has turned the sound off. */
    bool isOff() const noexcept                 { return off.load (std::memory_order_acquire); }

    /** The sound again (a source still far too loud turns it straight off again). */
    void turnOn() noexcept                      { off.store (false, std::memory_order_release); }

    /** The user's switch in Settings. Off: the sound is never touched. */
    void setEnabled (bool) noexcept;
    bool isEnabled() const noexcept             { return enabled.load (std::memory_order_relaxed); }

private:
    std::atomic<bool> off { false }, enabled { true };

    // The audio thread's.
    float gain = 1.0f, fadeStep = 0.01f;
    float hot = 0.0f, hotEnough = 144.0f;       // samples over the limit, less what has drained away
};

} // namespace label
