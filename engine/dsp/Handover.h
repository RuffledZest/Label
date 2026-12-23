#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <vector>

namespace label
{

/** Gives the audio thread a new version of something it reads (a sampler's sound) without locks,
    allocation or freeing on its side.

    Plain terms: the message thread publishes a finished object through one atomic pointer and keeps
    every version it published. The audio thread says, at the end of each block, which version is the
    oldest it still reads; the message thread frees the ones before that when it next publishes.

    T needs a `juce::uint32 generation` field, which is set here. */
template <typename T>
class Handover
{
public:
    Handover() = default;

    /** Message thread. */
    void publish (std::unique_ptr<T> next)
    {
        jassert (next != nullptr);
        next->generation = ++generations;
        published.store (next.get(), std::memory_order_release);
        kept.push_back (std::move (next));

        // The newest always stays: the audio thread may take it up at any moment.
        const auto inUse = oldestInUse.load (std::memory_order_acquire);
        while (kept.size() > 1 && kept.front()->generation < inUse)
            kept.erase (kept.begin());
    }

    /** Audio thread: the newest version (null before the first). */
    const T* newest() const noexcept                        { return published.load (std::memory_order_acquire); }

    /** Audio thread, after a block: no version before this one is read any more. */
    void stillReading (juce::uint32 oldest) noexcept        { oldestInUse.store (oldest, std::memory_order_release); }

    /** While no audio runs: nothing reads any version, so only the newest is needed. */
    void forgetOld()
    {
        if (kept.size() > 1)
            kept.erase (kept.begin(), kept.end() - 1);
        oldestInUse = generations;
    }

    int versionsKept() const noexcept                       { return (int) kept.size(); }

private:
    std::atomic<const T*> published { nullptr };
    std::atomic<juce::uint32> oldestInUse { 0 };
    std::vector<std::unique_ptr<T>> kept;                   // message thread, oldest first
    juce::uint32 generations = 0;

    JUCE_DECLARE_NON_COPYABLE (Handover)
};

} // namespace label
