#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>

namespace label
{

/** A 440 Hz sine that the audio device pulls from directly (M0 only).

    The audio thread runs audioDeviceIOCallbackWithContext() many times per
    second and must never wait, so this class shares state with the UI thread
    only through std::atomic values: no locks, no allocation, no file I/O.
*/
class TestTone final : public juce::AudioIODeviceCallback
{
public:
    void setEnabled (bool shouldPlay) noexcept    { enabled.store (shouldPlay, std::memory_order_relaxed); }
    bool isEnabled() const noexcept               { return enabled.load (std::memory_order_relaxed); }

    /** Highest absolute sample value written since the last call (linear, 0..1).
        Called from the UI thread; reading resets it so each call sees fresh peaks. */
    float takePeak() noexcept                     { return peak.exchange (0.0f, std::memory_order_relaxed); }

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

private:
    static constexpr double frequencyHz = 440.0;
    static constexpr float levelGain = 0.25f; // about -12 dBFS

    std::atomic<bool> enabled { false };
    std::atomic<float> peak { 0.0f };

    // Audio-thread-only state.
    double phase = 0.0;
    double phaseDelta = 0.0;
    juce::SmoothedValue<float> gain; // ramps on/off over a few ms so it never clicks
};

} // namespace label
