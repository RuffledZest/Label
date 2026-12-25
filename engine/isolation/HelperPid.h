#pragma once

#include <juce_core/juce_core.h>

#include <mutex>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <signal.h>
 #include <sys/wait.h>
#endif

namespace label::isolation
{

/** A helper's process: whether it has ended, and on macOS and Linux collecting it then. An ended child stays in the
    process table (a zombie, `<defunct>`) until its parent collects it with waitpid, and JUCE never
    does: every helper that crashed, was killed, or finished a scan stayed there until Label quit
    (#66). Shared with the thread that collects a crashed helper, which can outlive it. */
struct HelperPid
{
    ~HelperPid()
    {
       #if JUCE_WINDOWS
        if (process != nullptr)
            CloseHandle (process);
       #endif
    }

    /** The helper has answered, so it runs now, and this id is its own. */
    void set (int newPid)
    {
        const std::scoped_lock sl (lock);
        pid = newPid;

       #if JUCE_WINDOWS
        if (process == nullptr && pid > 0)
            process = OpenProcess (SYNCHRONIZE, FALSE, (DWORD) pid);
       #endif
    }

    /** Whether the process has ended; on macOS and Linux it's collected then (also true if there's
        none). */
    bool collectIfEnded()
    {
       #if ! JUCE_WINDOWS
        const std::scoped_lock sl (lock);

        if (pid <= 0)
            return true;

        pid_t state;
        while ((state = ::waitpid (pid, nullptr, WNOHANG)) == -1 && errno == EINTR) {}

        // Ended and now collected; or not our child any more (a host that collects its children
        // itself, as REAPER may for Label Vocal's helpers).
        if (state == pid || (state == -1 && errno == ECHILD))
            pid = 0;

        return pid <= 0;
       #else
        const std::scoped_lock sl (lock);
        return process != nullptr && WaitForSingleObject (process, 0) == WAIT_OBJECT_0;
       #endif
    }

    /** Label is done with the helper: it gets graceMs to quit by itself (it has been told to),
        then is killed; either way it's collected. Its pid is ours until then, so it can't belong
        to another process when it's killed. */
    void endAndCollect (int graceMs)
    {
       #if ! JUCE_WINDOWS
        for (int waited = 0; waited < graceMs; waited += 10)
        {
            if (collectIfEnded())
                return;

            juce::Thread::sleep (10);
        }

        const std::scoped_lock sl (lock);

        if (pid > 0)
        {
            pid_t state;
            while ((state = ::waitpid (pid, nullptr, WNOHANG)) == -1 && errno == EINTR) {}

            if (state == 0)
            {
                ::kill (pid, SIGKILL);
                while (::waitpid (pid, nullptr, 0) == -1 && errno == EINTR) {}
            }

            pid = 0;
        }
       #else
        juce::ignoreUnused (graceMs);
       #endif
    }

    std::mutex lock;
    int pid = 0;
   #if JUCE_WINDOWS
    HANDLE process = nullptr;
   #endif
};

} // namespace label::isolation
