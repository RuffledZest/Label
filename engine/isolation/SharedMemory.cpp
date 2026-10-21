#include "isolation/SharedMemory.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <semaphore.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <unistd.h>
 #include <cerrno>
 #include <ctime>
#endif

namespace label::isolation
{

namespace
{
   #if JUCE_WINDOWS
    juce::String windowsName (const juce::String& name)     { return "Local\\" + name; }
   #else
    // POSIX names start with one slash; macOS allows only 31 characters.
    juce::String posixName (const juce::String& name)       { return "/" + name.substring (0, 30); }
   #endif
}

//==============================================================================
std::unique_ptr<SharedMemory> SharedMemory::create (const juce::String& name, size_t bytes)
{
    std::unique_ptr<SharedMemory> m (new SharedMemory());
    m->name = name;
    m->bytes = bytes;
    m->owner = true;

   #if JUCE_WINDOWS
    const auto high = (DWORD) ((juce::uint64) bytes >> 32), low = (DWORD) (bytes & 0xffffffffu);
    m->handle = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, high, low, windowsName (name).toWideCharPointer());

    if (m->handle == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
        return {};

    m->address = MapViewOfFile (m->handle, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
   #else
    const auto fd = shm_open (posixName (name).toRawUTF8(), O_CREAT | O_EXCL | O_RDWR, 0600);

    if (fd < 0)
        return {};

    if (ftruncate (fd, (off_t) bytes) != 0)
    {
        close (fd);
        shm_unlink (posixName (name).toRawUTF8());
        return {};
    }

    auto* address = mmap (nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close (fd);
    m->address = address == MAP_FAILED ? nullptr : address;
   #endif

    if (m->address == nullptr)
        return {};

    std::memset (m->address, 0, bytes);
    return m;
}

std::unique_ptr<SharedMemory> SharedMemory::open (const juce::String& name, size_t bytes)
{
    std::unique_ptr<SharedMemory> m (new SharedMemory());
    m->name = name;
    m->bytes = bytes;

   #if JUCE_WINDOWS
    m->handle = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE, windowsName (name).toWideCharPointer());

    if (m->handle == nullptr)
        return {};

    m->address = MapViewOfFile (m->handle, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
   #else
    const auto fd = shm_open (posixName (name).toRawUTF8(), O_RDWR, 0600);

    if (fd < 0)
        return {};

    auto* address = mmap (nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close (fd);
    m->address = address == MAP_FAILED ? nullptr : address;
   #endif

    return m->address != nullptr ? std::move (m) : nullptr;
}

SharedMemory::~SharedMemory()
{
   #if JUCE_WINDOWS
    if (address != nullptr)
        UnmapViewOfFile (address);

    if (handle != nullptr)
        CloseHandle (handle);
   #else
    if (address != nullptr)
        munmap (address, bytes);

    if (owner)
        shm_unlink (posixName (name).toRawUTF8());
   #endif
}

//==============================================================================
std::unique_ptr<CrossProcessEvent> CrossProcessEvent::create (const juce::String& name)
{
    std::unique_ptr<CrossProcessEvent> e (new CrossProcessEvent());
    e->name = name;
    e->owner = true;

   #if JUCE_WINDOWS
    e->handle = CreateEventW (nullptr, FALSE, FALSE, windowsName (name).toWideCharPointer());
   #else
    auto* s = sem_open (posixName (name).toRawUTF8(), O_CREAT | O_EXCL, 0600, 0);
    e->handle = s == SEM_FAILED ? nullptr : s;
   #endif

    return e->handle != nullptr ? std::move (e) : nullptr;
}

std::unique_ptr<CrossProcessEvent> CrossProcessEvent::open (const juce::String& name)
{
    std::unique_ptr<CrossProcessEvent> e (new CrossProcessEvent());
    e->name = name;

   #if JUCE_WINDOWS
    e->handle = OpenEventW (EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, windowsName (name).toWideCharPointer());
   #else
    auto* s = sem_open (posixName (name).toRawUTF8(), 0);
    e->handle = s == SEM_FAILED ? nullptr : s;
   #endif

    return e->handle != nullptr ? std::move (e) : nullptr;
}

CrossProcessEvent::~CrossProcessEvent()
{
   #if JUCE_WINDOWS
    if (handle != nullptr)
        CloseHandle (handle);
   #else
    if (handle != nullptr)
        sem_close ((sem_t*) handle);

    if (owner)
        sem_unlink (posixName (name).toRawUTF8());
   #endif
}

void CrossProcessEvent::signal() noexcept
{
   #if JUCE_WINDOWS
    SetEvent (handle);
   #else
    sem_post ((sem_t*) handle);
   #endif
}

bool CrossProcessEvent::wait (int milliseconds) noexcept
{
   #if JUCE_WINDOWS
    return WaitForSingleObject (handle, (DWORD) milliseconds) == WAIT_OBJECT_0;
   #elif JUCE_LINUX || JUCE_BSD
    timespec until {};
    clock_gettime (CLOCK_REALTIME, &until);
    until.tv_sec += milliseconds / 1000;
    until.tv_nsec += (long) (milliseconds % 1000) * 1000000L;
    if (until.tv_nsec >= 1000000000L)
    {
        until.tv_sec += 1;
        until.tv_nsec -= 1000000000L;
    }

    while (sem_timedwait ((sem_t*) handle, &until) != 0)
        if (errno != EINTR)
            return false;

    return true;
   #else
    // macOS has no sem_timedwait: poll in short sleeps.
    const auto end = juce::Time::getMillisecondCounterHiRes() + milliseconds;

    for (;;)
    {
        if (sem_trywait ((sem_t*) handle) == 0)
            return true;

        if (juce::Time::getMillisecondCounterHiRes() >= end)
            return false;

        usleep (200);
    }
   #endif
}

} // namespace label::isolation
