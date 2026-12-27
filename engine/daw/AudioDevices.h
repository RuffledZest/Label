#pragma once

#include <utility>
#include <juce_core/juce_core.h>

/** What differs between Windows, macOS and Linux in how Label picks an audio device.

    DawEngine follows the system's default output (like a media player) unless the user picks a
    device. The "system" is Windows Audio (WASAPI) on Windows, Core Audio on macOS and ALSA on
    Linux, where ALSA's default device normally plays through a sound server (PipeWire or
    PulseAudio) that also follows the desktop's chosen output. */
namespace label::devices
{

/** The driver that follows the system's default output: where Label goes when a saved driver
    opens but doesn't play (a stuck driver, or one another app holds). */
inline juce::String systemDriver()
{
   #if JUCE_WINDOWS
    return "Windows Audio";
   #elif JUCE_MAC
    return "CoreAudio";
   #else
    return "ALSA";
   #endif
}

/** How messages name the system's default output: "the Windows default output". */
inline juce::String systemDefaultName()
{
   #if JUCE_WINDOWS
    return "Windows default";
   #elif JUCE_MAC
    return "macOS default";
   #else
    return "system default";
   #endif
}

/** Whether a device's outputs are physical sockets the user can choose between ("Main outputs
    3-4"). Under ALSA only a direct hardware device ("hw:") has them: the default device,
    PulseAudio, PipeWire and dmix are software devices that report a made-up maximum (32 or 64
    channels) and play only the first two, so choosing "3-4" there would be silent with no error.
    Interfaces with more outputs are reached through their hw: device or JACK. */
inline bool hasOutputPairs (const juce::String& driver, const juce::String& device)
{
    if (driver != "ALSA")
        return true;

    // JUCE names ALSA devices by their description, or by their id when there is none.
    return device.startsWith ("hw:") || device.contains ("Direct hardware device");
}

/** The output the user chose in Settings, when it isn't "follow the system": what to do as devices come
    and go. While it is unplugged (or asleep) the driver plays through another; Label says so, and goes
    back to it once it is there again. */
struct ChosenOutput
{
    juce::String driver, device; // empty: none chosen (the system's default is followed)
    int pair = 0;                // which of its outputs the master plays through (0: 1-2)
    bool gone = false;           // said so already
    bool tried = false;          // going back was tried since it appeared (it may refuse to open)

    enum class Next { nothing, sayGone, goBack, sayBack };

    Next next (bool isThere, bool playsThroughIt)
    {
        if (device.isEmpty())
            return Next::nothing;

        if (playsThroughIt)
        {
            tried = false;
            return std::exchange (gone, false) ? Next::sayBack : Next::nothing;
        }

        if (! isThere)
        {
            tried = false;
            return std::exchange (gone, true) ? Next::nothing : Next::sayGone;
        }

        return std::exchange (tried, true) ? Next::nothing : Next::goBack;
    }
};

} // namespace label::devices
