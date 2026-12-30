#pragma once

/** Keeps Windows from slowing this program down while its window is hidden or it has none.

    Plain terms: Windows 11 runs programs it takes for background work on less power (EcoQoS) and
    ignores their request for accurate timers. A helper that plays a plugin has no window at all, so
    it looks like background work while the user is listening to it, and so does Label behind another
    window. Each of Label's programs asks not to be treated that way as it starts. Not a higher
    priority: idle programs still use nothing. Elsewhere, and on Windows before 10 1709, it does nothing. */
namespace label::fullspeed
{

void ask();

/** Whether this program runs that way (false where ask() does nothing). For the tests. */
bool isOn();

} // namespace label::fullspeed
