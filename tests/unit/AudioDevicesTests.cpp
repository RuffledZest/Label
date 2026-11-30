// Platform rules for audio devices (daw/AudioDevices.h).
#include <doctest.h>
#include "daw/AudioDevices.h"

using namespace label;

TEST_CASE ("the fallback driver is the one that follows the system's default output")
{
   #if JUCE_WINDOWS
    CHECK (devices::systemDriver() == "Windows Audio");
    CHECK (devices::systemDefaultName() == "Windows default");
   #elif JUCE_MAC
    CHECK (devices::systemDriver() == "CoreAudio");
    CHECK (devices::systemDefaultName() == "macOS default");
   #else
    CHECK (devices::systemDriver() == "ALSA");
    CHECK (devices::systemDefaultName() == "system default");
   #endif
}

TEST_CASE ("only real outputs are offered as main output pairs")
{
    SUBCASE ("Windows, macOS and JACK devices list their outputs as they are")
    {
        CHECK (devices::hasOutputPairs ("Windows Audio", "Speakers (Realtek(R) Audio)"));
        CHECK (devices::hasOutputPairs ("ASIO", "Focusrite USB ASIO"));
        CHECK (devices::hasOutputPairs ("CoreAudio", "MacBook Pro Speakers"));
        CHECK (devices::hasOutputPairs ("JACK", "system"));
    }

    SUBCASE ("ALSA: a direct hardware device has its sockets")
    {
        CHECK (devices::hasOutputPairs ("ALSA", "hw:CARD=USB,DEV=0"));
        CHECK (devices::hasOutputPairs ("ALSA", "Scarlett 18i20 USB, USB Audio; Direct hardware device without any conversions"));
    }

    SUBCASE ("ALSA: sound servers and mixers play only the first pair, whatever they report")
    {
        CHECK_FALSE (devices::hasOutputPairs ("ALSA", "default"));
        CHECK_FALSE (devices::hasOutputPairs ("ALSA", "Default ALSA Output (currently PulseAudio Sound Server)"));
        CHECK_FALSE (devices::hasOutputPairs ("ALSA", "PulseAudio Sound Server"));
        CHECK_FALSE (devices::hasOutputPairs ("ALSA", "PipeWire Sound Server"));
        CHECK_FALSE (devices::hasOutputPairs ("ALSA", "HDA Intel PCH, ALC3246 Analog; Direct sample mixing device"));
    }
}
