#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** Owns Tracktion Engine and the audio device it plays through.

    Device policy: unless the user picks a specific output (device settings, later
    in M1), Label follows the Windows default output live, like a media player:
    switch speakers to headphones in Windows and Label moves with you.
*/
class DawEngine final : private juce::ChangeListener
{
public:
    DawEngine();
    ~DawEngine() override;

    te::Engine& getEngine() noexcept                    { return engine; }

    /** Label's own preferences (%APPDATA%/Label/Preferences.xml): last folder, device choice, ... */
    juce::PropertiesFile& getSettings() noexcept        { return *settings; }
    juce::AudioDeviceManager& getDeviceManager() noexcept { return engine.getDeviceManager().deviceManager; }

    /** Current output device as a bridge-ready object (null var if none). */
    juce::var describeOutputDevice();

    /** Everything the device settings panel shows: drivers, outputs, rates, buffer sizes. */
    juce::var describeDeviceOptions();

    /** Applies a settings change from the panel: { driver?, followSystem?, device?, input?, sampleRate?, bufferSize? }.
        An input set with { automatic: true } (arming a track) isn't remembered for the next launch.
        Returns { ok } or { ok: false, error }. Settings persist across launches. */
    juce::var applyDeviceSettings (const juce::var& change);

    /** Opens the driver's own settings window (ASIO drivers have one: buffer size, clock, routing).
        False if the device has none. */
    bool showControlPanel();

    /** Opens the system's default input (microphone) if no input is open. False if there is none
        or it couldn't be opened. */
    bool openDefaultInput();

    /** Called on the message thread whenever the output device or its settings change. */
    std::function<void()> onOutputDeviceChanged;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void followSystemDefaultOutput();
    void routeMasterToOutputPair (int pair);

    std::unique_ptr<juce::PropertiesFile> settings;
    te::Engine engine;
    bool followSystemOutput = true;
    juce::String lastDescribedDevice;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DawEngine)
};

} // namespace label
