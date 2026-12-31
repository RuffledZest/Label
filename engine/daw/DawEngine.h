#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "daw/AudioDevices.h"
#include "daw/SoundDelay.h"
#include "dsp/Loudness.h"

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

    /** The "Run inside Label" switch, per plugin (isolation::switchKey): such plugins load
        into Label itself (no crash protection, no added delay) instead of a helper program. */
    bool runsInsideLabel (const juce::String& pluginId) const;
    void setRunsInsideLabel (const juce::String& pluginId, bool inside);
    juce::AudioDeviceManager& getDeviceManager() noexcept { return engine.getDeviceManager().deviceManager; }

    /** Live loudness of everything Label sends to the audio device (mixing step 5), read on the
        message thread. Measured only while the device has fewer than 32 outputs open (see
        LoudnessTap); loudnessMeasured() says whether it is. */
    LoudnessMeter& getLoudnessMeter() noexcept          { return loudnessMeter; }
    bool loudnessMeasured() const noexcept              { return loudnessTapInstalled; }

    /** Turns the sound off if it is dangerously loud (dsp/OutputGuard); like the meter, only while
        the device has fewer than 32 outputs open. */
    OutputGuard& getOutputGuard() noexcept              { return outputGuard; }

    /** Called on the message thread when the guard turned the sound off (true), and when it is on again. */
    std::function<void (bool off)> onOutputGuard;

    /** Current output device as a bridge-ready object (null var if none). */
    juce::var describeOutputDevice();

    /** Everything the device settings panel shows: drivers, outputs, rates, buffer sizes. */
    juce::var describeDeviceOptions();

    /** Applies a settings change from the panel: { driver?, followSystem?, device?, input?, sampleRate?, bufferSize?, rawOutput?, outputGuard? }.
        An input set with { automatic: true } (arming a track) isn't remembered for the next launch.
        Returns { ok } or { ok: false, error }. Settings persist across launches. */
    juce::var applyDeviceSettings (const juce::var& change);

    /** Keeps the delay the user measured for the output that is open, or forgets it (daw/SoundDelay). */
    void setSoundDelay (std::optional<double> ms);

    /** Plays the calibration click through the open output, until turned off. */
    void setDelayClick (bool on);

    /** Called on the message thread for each click, with how long ago it was handed to the device. */
    std::function<void (int number, double agoMs)> onDelayClick;

    /** Opens the driver's own settings window (ASIO drivers have one: buffer size, clock, routing).
        False if the device has none. */
    bool showControlPanel();

    /** Opens the system's default input (microphone) if no input is open. False if there is none
        or it couldn't be opened. */
    bool openDefaultInput();

    /** Called on the message thread whenever the output device or its settings change. */
    std::function<void()> onOutputDeviceChanged;

    /** Something to tell the user about the audio device while Label runs. Message thread. */
    std::function<void (const juce::String&)> onNotice;

    /** Something to tell the user about the audio device at launch (empty if all is well),
        e.g. the saved device didn't play and Label moved to the Windows default. Taken once. */
    juce::String takeStartupNotice()                    { return std::exchange (startupNotice, {}); }

    /** The user stopped playback: don't restart it after a device switch (see resumePlayback). */
    void cancelResume();

    /** How hard Label's audio works, since the last resetLoad (or launch): what a big session
        costs (mixing step 9). Message thread. */
    struct Load
    {
        double seconds = 0;          // since the reset
        double blockMs = 0;          // how long one block of sound lasts (buffer / rate); 0: no device
        std::int64_t blocks = 0;     // blocks Tracktion played
        double meanMs = 0, maxMs = 0; // time it took per block: on average, and the longest
        double cpu = 0;              // the audio callback's share of each block's time now (0..1, smoothed)
        int slowBlocks = 0;          // blocks whose work took longer than they last: sound can drop out
        int driverDropouts = -1;     // dropouts the driver counted (-1: it doesn't count them, as WASAPI)
    };

    Load measureLoad();
    void resetLoad();

private:
    /** Installs the loudness tap as Tracktion's global output processor while the open device
        has few enough outputs for it, and takes it away when not. */
    void updateLoudnessTap();
    bool loudnessTapInstalled = false;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void followSystemDefaultOutput();

    /** The output chosen in Settings: says when it goes and goes back to it when it returns. Not for ASIO,
        which lists its drivers whether their device is connected or not. */
    void followChosenOutput();
    void rememberChosenOutput();
    void tell (const juce::String& message);
    bool goBackTo (const devices::ChosenOutput&);
    bool isRecording();
    devices::ChosenOutput chosenOutput;
    bool goBackAfterRecording = false;
    void routeMasterToOutputPair (int pair);

    /** True once the open device has called back (waits up to startTimeoutMs). */
    bool deviceIsRunning();

    /** Tracktion stops playback when the device restarts (another output, another rate): its
        transport stops once the playhead does, which is when the new device starts, up to a
        second or so later. Switching outputs shouldn't stop the song: what was playing before
        (not recording: a take can't carry on across devices) plays on from where it stopped,
        for resumeSeconds after the switch, unless the user stops it (cancelResume). */
    std::vector<te::TransportControl*> playingTransports();
    void resumePlayback (std::vector<te::TransportControl*>);
    std::vector<te::TransportControl*> toResume;
    te::LambdaTimer resumeTimer { [this] { resumeStopped(); } };
    int resumeChecks = 0;
    static constexpr int resumeSeconds = 2;
    void resumeStopped();

    /** An open device that stops calling back (seen on Linux: ALSA through PulseAudio never
        recovered from a stall in the machine) leaves the song silent with its playhead stuck.
        Every checkMs the message thread looks at the callback count; when it hasn't moved for
        stallMs, the device is closed and opened again with the same settings, and the song plays
        on. Once per stall: a device that still doesn't call back after that is left alone until it
        does (a stuck driver at launch is handled in the constructor). */
    void checkForStall();
    void restartStalledDevice();
    te::LambdaTimer stallTimer { [this] { checkForStall(); } };

    /** Tells onOutputGuard when the guard turned the sound off or it came back. */
    void checkOutputGuard();
    te::LambdaTimer guardTimer { [this] { checkOutputGuard(); } };
    bool guardWasOff = false;
    std::uint64_t lastBlocks = 0;
    int stalledMs = 0;
    bool restartedThisStall = false;
    static constexpr int checkMs = 250, stallMs = 1000;

    struct CallbackCounter;

    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::unique_ptr<juce::PropertiesFile> settings;
    LoudnessMeter loudnessMeter; // before the engine: the tap the engine owns uses it until it goes
    OutputGuard outputGuard;     // likewise
    te::Engine engine;
    std::unique_ptr<CallbackCounter> counter;
    std::unique_ptr<sounddelay::Click> delayClick; // while calibrating
    std::uint32_t lastDelayClick = 0;
    void checkDelayClick();
    te::LambdaTimer delayClickTimer { [this] { checkDelayClick(); } };
    juce::String bluetoothAsked; // the output isBluetooth was last asked about: asking takes a while
    bool bluetoothAnswer = false;
    juce::String startupNotice;
    bool followSystemOutput = true;
    juce::String lastDescribedDevice;

    /** One line in Label's log (the terminal on Linux and macOS) whenever the output device,
        its rate or its buffer changes, so a tester's log says what Label played through even
        when the window can't. */
    void logOutputDevice();
    juce::String lastLoggedDevice;

    /** Adds up dropouts as the device counts them: the driver's (ALSA xruns, ASIO, Core Audio;
        WASAPI doesn't count any) and JUCE's slow blocks (a callback that took longer than its
        block lasts). Both counts start again when the device restarts (CallbackCounter::starts);
        the totals here don't. Every checkMs, and before measureLoad. */
    void countDropouts();
    int lastDriverCount = -1, lastSlowCount = 0, lastStarts = 0;
    int driverDropouts = 0, slowBlocks = 0;            // since resetLoad
    bool driverCountsDropouts = false;
    double loadResetAt = juce::Time::getMillisecondCounterHiRes();

    /** A line every dropoutWindowMs while there are dropouts or slow blocks, with how many. */
    void logDropouts();
    int dropoutTicks = 0, driverInWindow = 0, slowInWindow = 0;
    static constexpr int dropoutWindowMs = 10000;

    /** On Linux's ALSA bridges to a sound server (PipeWire, PulseAudio): open two output channels
        (not the 64 offered) at 48 kHz unless the user chose a rate. Returns true if it changed setup. */
    bool fitToSoundServer (juce::AudioDeviceManager::AudioDeviceSetup&, const juce::String& driver) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DawEngine)
};

} // namespace label
