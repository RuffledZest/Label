#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_data_structures/juce_data_structures.h>

/** How long the sound takes from Label to the ear, per sound output, as the user measured it.

    A driver reports only the delay it knows of. Wireless headphones add a few hundred milliseconds
    that nothing reports, so the user lines a click up with a flash (Calibrate, in the window) and
    the result is kept with the app's settings under the output's name. The window then holds the
    playhead back by it (ui/src/state/heard.ts); the sound itself isn't changed. */
namespace label::sounddelay
{

inline constexpr double longestMs = 1000.0;

/** The delay measured for this output, if one was. */
std::optional<double> get (juce::PropertiesFile&, const juce::String& driver, const juce::String& device);

/** Keeps a measured delay for this output, or forgets it (nullopt). */
void set (juce::PropertiesFile&, const juce::String& driver, const juce::String& device, std::optional<double> ms);

/** Whether the system says this output is a Bluetooth one, so its reported delay can't be trusted.
    Windows only for now: false elsewhere, and when it can't tell. */
bool isBluetooth (const juce::String& device);

/** The click to calibrate with: a short tick every periodMs, added to what the open device plays.
    The window learns when each one was handed to the device, on the same clock as the playhead's
    positions, so what the user sets covers everything after that. */
class Click final : public juce::AudioIODeviceCallback
{
public:
    static constexpr int periodMs = 1200;

    struct Played
    {
        std::uint32_t number = 0; // counts up from 1; 0: none yet
        double atMs = 0;          // juce::Time::getMillisecondCounterHiRes
    };

    /** The newest click. Message thread. */
    Played newest() const noexcept;

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

private:
    double sampleRate = 48000.0;
    std::int64_t position = 0; // samples since the last click began
    std::atomic<double> playedAt { 0.0 };
    std::atomic<std::uint32_t> count { 0 };
};

} // namespace label::sounddelay
