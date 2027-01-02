#include "app/FullSpeed.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <initializer_list>

namespace label::fullspeed
{

namespace
{
    // ProcessPowerThrottling and its flags, written out: an older Windows SDK lacks the second one.
    constexpr auto powerThrottling = (PROCESS_INFORMATION_CLASS) 4;
    constexpr ULONG executionSpeed = 1, ignoreTimerResolution = 4;
    struct State { ULONG version = 1, controlled = 0, on = 0; };
}

bool ask()
{
    // Controlled and off: Windows no longer decides by itself. Windows 10 knows only the first flag
    // and refuses the call if the second is there.
    for (const auto flags : { executionSpeed | ignoreTimerResolution, executionSpeed })
    {
        State state { 1, flags, 0 };
        if (SetProcessInformation (GetCurrentProcess(), powerThrottling, &state, sizeof (state)))
            return true;
    }

    return false;
}

std::optional<bool> isOn()
{
    State state;
    if (! GetProcessInformation (GetCurrentProcess(), powerThrottling, &state, sizeof (state)))
        return {};

    return (state.controlled & executionSpeed) != 0 && (state.on & executionSpeed) == 0;
}

} // namespace label::fullspeed

#else

namespace label::fullspeed
{
bool ask() { return false; }
std::optional<bool> isOn() { return {}; }
} // namespace label::fullspeed

#endif
