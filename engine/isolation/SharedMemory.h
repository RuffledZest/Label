#pragma once

#include <juce_core/juce_core.h>

namespace label::isolation
{

/** A block of memory two processes see at once (Label and a plugin helper).

    Created by Label under a random name, opened by the helper with that name. Memory, not a
    file: Windows' paging file mapping, or POSIX shm_open. Zero-filled when created. */
class SharedMemory final
{
public:
    /** Creates a new block of `bytes` under `name` (fails if the name exists). */
    static std::unique_ptr<SharedMemory> create (const juce::String& name, size_t bytes);

    /** Opens a block another process created. */
    static std::unique_ptr<SharedMemory> open (const juce::String& name, size_t bytes);

    ~SharedMemory();

    void* data() const noexcept         { return address; }
    size_t size() const noexcept        { return bytes; }

private:
    SharedMemory() = default;

    void* address = nullptr;
    size_t bytes = 0;
    bool owner = false;
    juce::String name;
   #if JUCE_WINDOWS
    void* handle = nullptr;
   #endif
};

/** A wake-up call between processes: one side signals, the other waits for it.

    Signalling never blocks, so the audio thread may do it. Windows: a named auto-reset event;
    elsewhere a named POSIX semaphore. */
class CrossProcessEvent final
{
public:
    static std::unique_ptr<CrossProcessEvent> create (const juce::String& name);
    static std::unique_ptr<CrossProcessEvent> open (const juce::String& name);
    ~CrossProcessEvent();

    void signal() noexcept;

    /** True if signalled within the time (signals while nobody waits are remembered). */
    bool wait (int milliseconds) noexcept;

private:
    CrossProcessEvent() = default;

    void* handle = nullptr;
    bool owner = false;
    juce::String name;
};

} // namespace label::isolation
