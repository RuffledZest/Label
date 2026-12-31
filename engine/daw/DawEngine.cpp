#include "daw/DawEngine.h"

#include <atomic>
#include "daw/AppFolders.h"
#include "daw/AudioDevices.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Log.h"
#include "daw/PropertyStorage.h"
#include "daw/Recording.h"
#include "daw/SystemAudio.h"
#include "isolation/IsolatedPlugin.h"

#if JUCE_WINDOWS
namespace juce::WasapiClasses
{
    extern std::atomic<bool> wasapiRawOutput; // patches/juce/0006
}
#endif

namespace label
{

namespace
{
    /** Engine-wide behaviour switches for Label. */
    struct LabelEngineBehaviour final : te::EngineBehaviour
    {
        // Inputs open only when the user picks one in audio settings (opening one can prompt
        // for microphone access).
        bool shouldOpenAudioInputByDefault() override { return false; }

        // Takes go into the song's audio/ folder.
        juce::File getFileForNewAudioRecording (te::Track& track, const juce::String& extension) override { return recording::fileForTake (track, extension); }

        // A muted track is silent everywhere, including the buses it sends to (except while a
        // stem render mutes it to hear only what it sends).
        bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin& send) override { return Exporter::sendsWhileMuted (send); }

        // MIDI clips play through the node that stops notes an edit removes (daw/Instruments.h).
        void newClipCreated (te::Clip& clip, bool) override { instruments::newClipCreated (clip); }
    };

    /** Tracktion's own warnings (a recording that couldn't start, a disk almost full) as Label's notices. Its
        own way is a small bubble beside the mouse, which the window covers. */
    struct LabelUIBehaviour final : te::UIBehaviour
    {
        explicit LabelUIBehaviour (std::function<void (const juce::String&)> t) : tell (std::move (t)) {}

        void showWarningAlert (const juce::String&, const juce::String& message) override   { showWarningMessage (message); }
        void showInfoMessage (const juce::String& message) override                         { showWarningMessage (message); }

        void showWarningMessage (const juce::String& message) override
        {
            tell (message.contains ("disk space is getting dangerously low")
                      ? juce::String ("The disk is almost full, so the recording was stopped. What was recorded until now is kept.")
                      : message);
        }

        std::function<void (const juce::String&)> tell;
    };

    std::unique_ptr<juce::PropertiesFile> openSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "Preferences";
        options.folderName = LABEL_PRODUCT_NAME;
        options.filenameSuffix = ".xml";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        options.millisecondsBeforeSaving = 500;
        options.osxLibrarySubFolder = "Application Support"; // where JUCE put it anyway, minus its assertion

       #if JUCE_LINUX || JUCE_BSD
        // JUCE would put it in ~/Label, a folder in the user's home; Linux keeps app settings in
        // ~/.config (with Label's recovery and crash notes). Bring along one from an earlier build.
        const auto file = localDataFolder().getChildFile ("Preferences.xml");

        if (const auto old = options.getDefaultFile(); old.existsAsFile() && ! file.exists())
        {
            file.getParentDirectory().createDirectory();

            if (old.moveFileTo (file) && old.getParentDirectory().getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
                old.getParentDirectory().deleteFile();
        }

        return std::make_unique<juce::PropertiesFile> (file, options);
       #else
        return std::make_unique<juce::PropertiesFile> (options);
       #endif
    }

    juce::var makeObject (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* object = new juce::DynamicObject();

        for (const auto& [key, value] : fields)
            object->setProperty (key, value);

        return juce::var (object);
    }
}

namespace
{
    /** Drivers offered in settings. On Windows: the three WASAPI modes and ASIO (audio
        interfaces' own low-latency drivers). */
    bool isSupportedDriver (const juce::String& typeName)
    {
       #if JUCE_WINDOWS
        return typeName.startsWith ("Windows Audio") || typeName == "ASIO";
       #else
        juce::ignoreUnused (typeName);
        return true;
       #endif
    }

    /** Whether the driver's output skips the computer's own audio effects; void where there's nothing to
        choose (ASIO and Exclusive Mode always do; macOS and Linux have none in the way). */
    juce::var rawOutputOf (const juce::String& driver)
    {
       #if JUCE_WINDOWS
        if (driver.startsWith ("Windows Audio") && ! driver.contains ("Exclusive"))
            return juce::WasapiClasses::wasapiRawOutput.load();
       #endif
        juce::ignoreUnused (driver);
        return {};
    }

    /** ASIO and other drivers where one device is both input and output, and there is no
        system default to follow. */
    bool isSingleDeviceDriver (juce::AudioIODeviceType* type)
    {
        return type != nullptr && ! type->hasSeparateInputsAndOutputs();
    }

    /** All of an interface's inputs open with it, so each can feed a track (JUCE ignores channels
        a device doesn't have). */
    constexpr int maxInputChannels = 64;

    /** The output pair the master plays through: index 0 = channels 1-2, 1 = 3-4, ... */
    int outputPairOf (const juce::AudioDeviceManager::AudioDeviceSetup& setup)
    {
        return setup.useDefaultOutputChannels ? 0 : std::max (0, setup.outputChannels.findNextSetBit (0) / 2);
    }

    juce::var ok()                                { return makeObject ({ { "ok", true } }); }
    juce::var fail (const juce::String& message)  { return makeObject ({ { "ok", false }, { "error", message } }); }

    juce::var number (const juce::var& v)
    {
        return (v.isDouble() || v.isInt() || v.isInt64()) ? v : juce::var();
    }

    /** How long a device may take to start calling back after it opens. Working devices start
        within a few blocks (well under 100 ms); this is only reached when one is stuck. */
    constexpr int startTimeoutMs = 1500;
}

/** Counts the device's audio callbacks, so Label can tell a device that opened from one that
    plays: a stuck driver (seen with Realtek ASIO) opens without error and then never calls back,
    which would leave the user in silence. Audio thread: one atomic increment, outputs zeroed
    (JUCE adds every callback's output together). */
struct DawEngine::CallbackCounter final : juce::AudioIODeviceCallback
{
    std::atomic<std::uint64_t> blocks { 0 };
    std::atomic<int> starts { 0 };   // the device (re)started: its dropout counts began again

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int i = 0; i < numOutputs; ++i)
            if (outputs[i] != nullptr)
                juce::FloatVectorOperations::clear (outputs[i], numSamples);

        blocks.fetch_add (1, std::memory_order_relaxed);
    }

    void audioDeviceAboutToStart (juce::AudioIODevice*) override { starts.fetch_add (1); }
    void audioDeviceStopped() override {}
};

std::vector<te::TransportControl*> DawEngine::playingTransports()
{
    std::vector<te::TransportControl*> playing;

    for (auto* transport : te::TransportControl::getAllActiveTransports (engine))
        if (transport->isPlaying() && ! transport->isRecording())
            playing.push_back (transport);

    return playing;
}

void DawEngine::resumePlayback (std::vector<te::TransportControl*> transports)
{
    if (transports.empty())
        return;

    toResume = std::move (transports);
    resumeChecks = 0;
    resumeStopped();
    resumeTimer.startTimer (50);
}

void DawEngine::resumeStopped()
{
    // Only transports still open (a song closed meanwhile is gone from the list).
    const auto active = te::TransportControl::getAllActiveTransports (engine);

    for (auto* transport : toResume)
        if (active.contains (transport) && ! transport->isPlaying() && ! transport->isRecording())
            transport->play (false);

    // Tracktion's stop comes when the new device starts: keep watching for a while.
    if (++resumeChecks > resumeSeconds * 20)
        cancelResume();
}

void DawEngine::cancelResume()
{
    resumeTimer.stopTimer();
    toResume.clear();
}

bool DawEngine::deviceIsRunning()
{
    if (getDeviceManager().getCurrentAudioDevice() == nullptr)
        return false;

    // Two blocks after now: the first may have been counted just before a restart.
    const auto start = counter->blocks.load();
    const auto waitStarted = juce::Time::getMillisecondCounter(); // time since then: the counter wraps every 49.7 days

    while (counter->blocks.load() < start + 2)
    {
        if (juce::Time::getMillisecondCounter() - waitStarted > (juce::uint32) startTimeoutMs)
            return false;

        juce::Thread::sleep (5);
    }

    return true;
}

/** Whether Label's output skips the computer's own audio effects, now and for the devices opened from
    here on. Before the engine is made: it opens the output. */
static std::unique_ptr<juce::PropertiesFile> withRawOutput (std::unique_ptr<juce::PropertiesFile> settings)
{
   #if JUCE_WINDOWS
    juce::WasapiClasses::wasapiRawOutput = settings->getBoolValue ("rawOutput", true);
   #endif
    return settings;
}

DawEngine::DawEngine()
    : settings (withRawOutput (openSettings())),
      engine (std::make_unique<PropertyStorage>(),
              std::make_unique<LabelUIBehaviour> ([this, alive = alive] (const juce::String& message)
              {
                  // From whichever thread Tracktion says it on, and maybe before the engine is all there.
                  juce::MessageManager::callAsync ([this, alive, message] { if (*alive) tell (message); });
              }),
              std::make_unique<LabelEngineBehaviour>()),
      counter (std::make_unique<CallbackCounter>())
{
    followSystemOutput = settings->getBoolValue ("followSystemOutput", true);
    outputGuard.setEnabled (settings->getBoolValue ("outputGuard", true));
    effects::registerBuiltIns (engine);
    systemaudio::addTo (engine.getAudioFileFormatManager().readFormatManager);

    // Third-party plugins run in helper programs, so one that crashes can't take Label down,
    // unless the user switched a plugin to run inside Label (faster, no crash protection).
    isolation::install (engine, [this] (const juce::PluginDescription& d) { return runsInsideLabel (isolation::switchKey (d)); });

   #if JUCE_WINDOWS
    // Settings from an earlier run may name another driver (e.g. DirectSound); keep to WASAPI.
    if (! isSupportedDriver (getDeviceManager().getCurrentAudioDeviceType()))
        getDeviceManager().setCurrentAudioDeviceType ("Windows Audio", true);
   #endif

    getDeviceManager().addAudioCallback (counter.get());
    getDeviceManager().addChangeListener (this);

    followSystemDefaultOutput();

    if (! followSystemOutput)
    {
        chosenOutput.driver = settings->getValue ("chosenOutputDriver");
        chosenOutput.device = settings->getValue ("chosenOutput");
        chosenOutput.pair = settings->getIntValue ("chosenOutputPair");
        if (chosenOutput.device.isEmpty())
            rememberChosenOutput(); // chosen before Label kept it
        followChosenOutput();
    }

    // A driver saved last time that opens but doesn't play (stuck, or taken by another app):
    // start on the system's default output instead of in silence, and say why once the window
    // is up. (devices::systemDriver: Windows Audio, Core Audio or ALSA.)
    if (getDeviceManager().getCurrentAudioDevice() != nullptr && ! deviceIsRunning())
    {
        const auto stuck = getDeviceManager().getCurrentAudioDevice()->getName();
        auto* change = new juce::DynamicObject();
        change->setProperty ("driver", devices::systemDriver());
        change->setProperty ("followSystem", true);
        const auto result = applyDeviceSettings (juce::var (change));

        startupNotice = stuck + " didn't play any sound when Label started"
                        + ((bool) result["ok"] ? ", so Label is using the " + devices::systemDefaultName() + " output. "
                                               : juce::String (". "))
                        + "Another program may be using it, or its driver needs a restart (Settings, Ctrl+,).";
    }

    // Tracktion remembers the whole device setup, inputs included. Only an input the user chose
    // in Settings opens at launch; one opened for arming a track doesn't (Windows shows
    // the microphone as in use while it is open).
    if (const auto setup = getDeviceManager().getAudioDeviceSetup();
        setup.inputDeviceName.isNotEmpty() && setup.inputDeviceName != settings->getValue ("chosenInput"))
    {
        auto* close = new juce::DynamicObject();
        close->setProperty ("input", juce::String());
        close->setProperty ("automatic", true);
        applyDeviceSettings (juce::var (close));
    }

    // Linux's sound servers: two channels at 48 kHz (see fitToSoundServer).
    if (auto setup = getDeviceManager().getAudioDeviceSetup();
        getDeviceManager().getCurrentAudioDevice() != nullptr && fitToSoundServer (setup, getDeviceManager().getCurrentAudioDeviceType()))
        getDeviceManager().setAudioDeviceSetup (setup, true);

    updateLoudnessTap();
    logOutputDevice();
    stallTimer.startTimer (checkMs);
    guardTimer.startTimer (100);
}

bool DawEngine::fitToSoundServer (juce::AudioDeviceManager::AudioDeviceSetup& setup, const juce::String& driver) const
{
    // Only ALSA's bridges to a sound server (PipeWire, PulseAudio): a real interface (hw:) keeps
    // its channels and rate, and other systems' drivers are left alone.
    if (devices::hasOutputPairs (driver, setup.outputDeviceName))
        return false;

    auto changed = false;

    // The bridge offers up to 64 channels and JUCE opens them all by default; the sound server
    // then mixes 64 down to 2 on every block (seen on PipeWire, Linux Mint, 5 Dec 2026). Open the pair.
    if (setup.useDefaultOutputChannels || setup.outputChannels.countNumberOfSetBits() != 2 || ! setup.outputChannels[0] || ! setup.outputChannels[1])
    {
        setup.useDefaultOutputChannels = false;
        setup.outputChannels.clear();
        setup.outputChannels.setRange (0, 2, true);
        changed = true;
    }

    // Sound servers run at 48 kHz unless set otherwise; at 44.1 every block is resampled on the
    // way out. Until the user picks a rate in Settings (owner's decision, 5 Dec 2026).
    if (settings->getDoubleValue ("chosenSampleRate", 0.0) <= 0.0 && setup.sampleRate != 48000.0)
    {
        setup.sampleRate = 48000.0;
        changed = true;
    }

    return changed;
}

void DawEngine::logOutputDevice()
{
    auto* device = getDeviceManager().getCurrentAudioDevice();
    juce::String line = "no sound output open";

    if (device != nullptr)
    {
        const auto rate = device->getCurrentSampleRate();
        const auto buffer = device->getCurrentBufferSizeSamples();
        line = "sound output " + device->getTypeName() + " / " + device->getName()
             + ", " + juce::String (device->getActiveOutputChannels().countNumberOfSetBits()) + " channels"
             + ", " + juce::String (juce::roundToInt (rate)) + " Hz, buffer " + juce::String (buffer)
             + (rate > 0 ? " (" + juce::String (1000.0 * buffer / rate, 1) + " ms)" : juce::String());
    }

    if (line != lastLoggedDevice)
    {
        lastLoggedDevice = line;
        logLine (line);
    }
}

void DawEngine::checkOutputGuard()
{
    const auto off = outputGuard.isOff();

    if (off == guardWasOff)
        return;

    guardWasOff = off;
    logLine (off ? "The sound got dangerously loud and was turned off" : "The sound is on again");

    if (onOutputGuard)
        onOutputGuard (off);
}

void DawEngine::checkForStall()
{
    logDropouts();

    if (goBackAfterRecording && ! isRecording())
        followChosenOutput();

    const auto blocks = counter->blocks.load();

    if (blocks != lastBlocks || getDeviceManager().getCurrentAudioDevice() == nullptr)
    {
        lastBlocks = blocks;
        stalledMs = 0;
        restartedThisStall = false;
        return;
    }

    stalledMs += checkMs;

    if (stalledMs >= stallMs && ! restartedThisStall)
    {
        restartedThisStall = true;
        restartStalledDevice();
    }
}

void DawEngine::countDropouts()
{
    auto& dm = getDeviceManager();
    auto* device = dm.getCurrentAudioDevice();

    // The device manager's count is the driver's plus JUCE's slow blocks. The driver counts on its
    // own thread: read it on both sides, so one counted in between isn't taken for a slow block.
    int driver = -1, slow = 0;
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        driver = device != nullptr ? device->getXRunCount() : -1;
        slow = dm.getXRunCount() - juce::jmax (0, driver);

        if ((device != nullptr ? device->getXRunCount() : -1) == driver)
            break;
    }

    // Both counts begin again when the device (re)starts. After a start, a count lower than last
    // time is all new; otherwise a lower count is a misread, and adds nothing.
    const auto starts = counter->starts.load();
    const auto restarted = starts != lastStarts;
    lastStarts = starts;
    const auto added = [restarted] (int now, int before)
    {
        return now >= before ? now - before : (restarted ? now : 0);
    };

    if (driver >= 0)
    {
        const auto n = lastDriverCount >= 0 ? added (driver, lastDriverCount) : driver;
        driverDropouts += n;
        driverInWindow += n;
        driverCountsDropouts = true;
    }

    const auto n = added (juce::jmax (0, slow), lastSlowCount);
    slowBlocks += n;
    slowInWindow += n;

    lastDriverCount = driver;
    lastSlowCount = juce::jmax (0, slow);
}

void DawEngine::logDropouts()
{
    // Short gaps the stall watchdog doesn't see. A line every 10 s while they happen, nothing
    // while the sound is clean.
    countDropouts();

    if (++dropoutTicks * checkMs < dropoutWindowMs)
        return;

    if (driverInWindow > 0 || slowInWindow > 0)
    {
        auto* device = getDeviceManager().getCurrentAudioDevice();
        logLine (juce::String (driverInWindow) + " dropouts (xruns) and " + juce::String (slowInWindow)
                 + " blocks slower than real time in the last " + juce::String (dropoutWindowMs / 1000)
                 + " s, buffer " + juce::String (device != nullptr ? device->getCurrentBufferSizeSamples() : 0));
    }

    dropoutTicks = 0;
    driverInWindow = 0;
    slowInWindow = 0;
}

DawEngine::Load DawEngine::measureLoad()
{
    countDropouts();

    Load load;
    load.seconds = (juce::Time::getMillisecondCounterHiRes() - loadResetAt) / 1000.0;
    load.slowBlocks = slowBlocks;
    load.driverDropouts = driverCountsDropouts ? driverDropouts : -1;

    auto& dm = getDeviceManager();
    load.cpu = dm.getCpuUsage();

    if (auto* device = dm.getCurrentAudioDevice(); device != nullptr && device->getCurrentSampleRate() > 0)
        load.blockMs = 1000.0 * device->getCurrentBufferSizeSamples() / device->getCurrentSampleRate();

    const auto stats = engine.getDeviceManager().getCPUStatistics();
    load.blocks = stats.numRuns;
    load.meanMs = stats.meanSeconds * 1000.0;
    load.maxMs = stats.maximumSeconds * 1000.0;
    return load;
}

void DawEngine::resetLoad()
{
    countDropouts();
    slowBlocks = 0;
    driverDropouts = 0;
    driverCountsDropouts = false;
    loadResetAt = juce::Time::getMillisecondCounterHiRes();
    engine.getDeviceManager().restCPUStatistics(); // (sic) cleared before the next block
}

void DawEngine::restartStalledDevice()
{
    // The song plays on from where it stopped (Tracktion stops it when the device restarts).
    const auto playing = playingTransports();
    auto& dm = getDeviceManager();
    const auto setup = dm.getAudioDeviceSetup();

    logLine (dm.getCurrentAudioDevice()->getName() + " stopped playing for "
             + juce::String (stalledMs) + " ms; reopening it");
    dm.closeAudioDevice();

    if (dm.setAudioDeviceSetup (setup, true).isEmpty() && dm.getCurrentAudioDevice() != nullptr)
        routeMasterToOutputPair (outputPairOf (dm.getAudioDeviceSetup()));

    logLine (dm.getCurrentAudioDevice() != nullptr ? "reopened " + dm.getCurrentAudioDevice()->getName()
                                                    : juce::String ("couldn't reopen the sound output"));
    resumePlayback (playing);
}

DawEngine::~DawEngine()
{
    *alive = false;
    stallTimer.stopTimer();
    engine.getDeviceManager().setGlobalOutputAudioProcessor (nullptr);
    setDelayClick (false);
    getDeviceManager().removeAudioCallback (counter.get());
    getDeviceManager().removeChangeListener (this);
    engine.getDeviceManager().saveSettings();
    settings->saveIfNeeded();
}

juce::var DawEngine::describeOutputDevice()
{
    auto* device = getDeviceManager().getCurrentAudioDevice();

    if (device == nullptr)
        return {};

    const auto sampleRate = device->getCurrentSampleRate();
    const auto bufferSize = device->getCurrentBufferSizeSamples();
    const auto latencySamples = device->getOutputLatencyInSamples() + bufferSize;
    const auto setup = getDeviceManager().getAudioDeviceSetup();
    const auto inputOpen = device->getActiveInputChannels().countNumberOfSetBits() > 0;
    const auto singleDevice = isSingleDeviceDriver (getDeviceManager().getCurrentDeviceTypeObject());

    // Output pairs, for interfaces with more than two outputs: "1-2", "3-4", ... Only the first
    // for software devices that report channels they don't play (devices::hasOutputPairs).
    juce::Array<juce::var> pairs;
    const auto outputs = device->getOutputChannelNames();
    const auto pairLimit = devices::hasOutputPairs (device->getTypeName(), device->getName()) ? outputs.size() : 2;
    for (int i = 0; i + 1 < std::min (outputs.size(), pairLimit); i += 2)
        pairs.add (juce::String (i + 1) + "-" + juce::String (i + 2) + " (" + outputs[i] + " / " + outputs[i + 1] + ")");

    if (std::exchange (bluetoothAsked, device->getName()) != device->getName())
        bluetoothAnswer = sounddelay::isBluetooth (device->getName());

    const auto measured = sounddelay::get (*settings, device->getTypeName(), device->getName());

    return makeObject ({ { "driver", device->getTypeName() },
                         { "device", device->getName() },
                         { "input", inputOpen ? juce::var (setup.inputDeviceName) : juce::var() },
                         { "sampleRate", sampleRate },
                         { "bufferSize", bufferSize },
                         { "outputLatencyMs", sampleRate > 0 ? 1000.0 * latencySamples / sampleRate : 0.0 },
                         { "measuredDelayMs", measured.has_value() ? juce::var (*measured) : juce::var() },
                         { "bluetooth", bluetoothAnswer },
                         { "followsSystem", followSystemOutput && ! singleDevice },
                         { "outputPairs", pairs },
                         { "outputPair", outputPairOf (setup) },
                         { "hasControlPanel", device->hasControlPanel() } });
}

void DawEngine::setSoundDelay (std::optional<double> ms)
{
    if (auto* device = getDeviceManager().getCurrentAudioDevice())
        sounddelay::set (*settings, device->getTypeName(), device->getName(), ms);

    if (onOutputDeviceChanged)
        onOutputDeviceChanged();
}

void DawEngine::setDelayClick (bool on)
{
    if (on == (delayClick != nullptr))
        return;

    if (on)
    {
        delayClick = std::make_unique<sounddelay::Click>();
        lastDelayClick = 0;
        getDeviceManager().addAudioCallback (delayClick.get());
        delayClickTimer.startTimer (5);
        return;
    }

    delayClickTimer.stopTimer();
    getDeviceManager().removeAudioCallback (delayClick.get()); // returns once the audio thread is done with it
    delayClick = nullptr;
}

void DawEngine::checkDelayClick()
{
    const auto played = delayClick->newest();

    if (std::exchange (lastDelayClick, played.number) != played.number && onDelayClick)
        onDelayClick ((int) played.number, juce::Time::getMillisecondCounterHiRes() - played.atMs);
}

juce::var DawEngine::describeDeviceOptions()
{
    auto& dm = getDeviceManager();

    juce::Array<juce::var> drivers;
    for (auto* type : dm.getAvailableDeviceTypes())
        if (isSupportedDriver (type->getTypeName()))
            drivers.add (type->getTypeName());

    juce::Array<juce::var> outputs, inputs;
    juce::String systemDefault, systemDefaultInput;

    if (auto* type = dm.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        const auto names = type->getDeviceNames (false);

        for (const auto& name : names)
            outputs.add (name);

        if (const auto index = type->getDefaultDeviceIndex (false); juce::isPositiveAndBelow (index, names.size()))
            systemDefault = names[index];

        const auto inputNames = type->getDeviceNames (true);

        for (const auto& name : inputNames)
            inputs.add (name);

        if (const auto index = type->getDefaultDeviceIndex (true); juce::isPositiveAndBelow (index, inputNames.size()))
            systemDefaultInput = inputNames[index];
    }

    juce::Array<juce::var> rates, buffers;

    if (auto* device = dm.getCurrentAudioDevice())
    {
        for (auto rate : device->getAvailableSampleRates())
            rates.add (rate);

        for (auto size : device->getAvailableBufferSizes())
            buffers.add (size);
    }

    return makeObject ({ { "drivers", drivers },
                         { "driver", dm.getCurrentAudioDeviceType() },
                         { "outputs", outputs },
                         { "systemDefault", systemDefault },
                         { "inputs", inputs },
                         { "systemDefaultInput", systemDefaultInput },
                         { "rawOutput", rawOutputOf (dm.getCurrentAudioDeviceType()) },
                         { "outputGuard", outputGuard.isEnabled() },
                         { "sampleRates", rates },
                         { "bufferSizes", buffers },
                         { "current", describeOutputDevice() } });
}

void DawEngine::routeMasterToOutputPair (int pair)
{
    auto& devices = engine.getDeviceManager();
    devices.rescanWaveDeviceList();

    for (auto* output : devices.getWaveOutputDevices())
    {
        const auto& channels = output->getChannels();

        if (output->isEnabled() && channels.getNumChannels() > 0 && channels[0].indexInDevice == pair * 2)
        {
            devices.setDefaultWaveOutDevice (output->getDeviceID());
            return;
        }
    }
}

bool DawEngine::showControlPanel()
{
    auto* device = getDeviceManager().getCurrentAudioDevice();

    if (device == nullptr || ! device->hasControlPanel())
        return false;

    // Drivers may change the buffer size or rate in their panel: reopen with what they chose.
    if (device->showControlPanel())
        getDeviceManager().restartLastAudioDevice();

    return true;
}

bool DawEngine::openDefaultInput()
{
    auto* type = getDeviceManager().getCurrentDeviceTypeObject();

    if (type == nullptr)
        return false;

    if (auto* device = getDeviceManager().getCurrentAudioDevice(); device != nullptr && device->getActiveInputChannels().countNumberOfSetBits() > 0)
        return true;

    type->scanForDevices();
    const auto names = type->getDeviceNames (true);
    const auto index = type->getDefaultDeviceIndex (true);

    if (! juce::isPositiveAndBelow (index, names.size()))
        return false;

    auto change = new juce::DynamicObject();
    change->setProperty ("input", names[index]);
    change->setProperty ("automatic", true);
    return (bool) applyDeviceSettings (juce::var (change))["ok"];
}

juce::var DawEngine::applyDeviceSettings (const juce::var& change)
{
    if (change["outputGuard"].isBool())
    {
        settings->setValue ("outputGuard", (bool) change["outputGuard"]);
        outputGuard.setEnabled ((bool) change["outputGuard"]);

        // Sent on its own (with the command's type): nothing about the device, which plays on untouched.
        if (const auto* o = change.getDynamicObject(); o != nullptr && o->getProperties().size() <= 2)
            return ok();
    }

    // Whatever happens below (a new device, or back to the old one), the song plays on.
    const struct Resume
    {
        DawEngine& owner;
        std::vector<te::TransportControl*> playing = owner.playingTransports();
        ~Resume() { owner.resumePlayback (playing); }
    } resume { *this };

    auto& dm = getDeviceManager();
    const auto previousDriver = dm.getCurrentAudioDeviceType();
    const auto previousSetup = dm.getAudioDeviceSetup();
   #if JUCE_WINDOWS
    const bool previousRaw = juce::WasapiClasses::wasapiRawOutput;
   #endif

    // If a change leaves no working output, go back to what played before: never leave the user silent.
    const auto revert = [&] (const juce::String& message)
    {
       #if JUCE_WINDOWS
        if (juce::WasapiClasses::wasapiRawOutput != previousRaw)
        {
            juce::WasapiClasses::wasapiRawOutput = previousRaw;
            settings->setValue ("rawOutput", previousRaw);
            dm.closeAudioDevice();
        }
       #endif

        if (dm.getCurrentAudioDeviceType() != previousDriver)
            dm.setCurrentAudioDeviceType (previousDriver, true);

        dm.setAudioDeviceSetup (previousSetup, true);
        return fail (message);
    };

    if (const auto driver = change["driver"].toString(); driver.isNotEmpty() && driver != previousDriver)
    {
        if (! isSupportedDriver (driver))
            return fail ("Unknown audio driver: " + driver);

        dm.setCurrentAudioDeviceType (driver, true);

        if (dm.getCurrentAudioDevice() == nullptr)
            return revert (driver + " couldn't open this output, so Label kept the previous driver. "
                           "Some devices (often Bluetooth) don't support it, or another app is using the device exclusively.");
    }

    if (change["followSystem"].isBool())
    {
        followSystemOutput = (bool) change["followSystem"];
        settings->setValue ("followSystemOutput", followSystemOutput);
    }

    auto setup = dm.getAudioDeviceSetup();
    auto* currentType = dm.getCurrentDeviceTypeObject();

    if (followSystemOutput && ! isSingleDeviceDriver (currentType))
    {
        if (auto* type = dm.getCurrentDeviceTypeObject())
        {
            const auto names = type->getDeviceNames (false);
            const auto index = type->getDefaultDeviceIndex (false);

            if (juce::isPositiveAndBelow (index, names.size()))
                setup.outputDeviceName = names[index];
        }
    }
    else if (change["device"].isString())
    {
        setup.outputDeviceName = change["device"].toString();
    }
    else if (dm.getCurrentAudioDeviceType() != previousDriver)
    {
        // A new driver opens its default device; stay on the one the user chose if this driver has it.
        if (auto* type = dm.getCurrentDeviceTypeObject(); type != nullptr && type->getDeviceNames (false).contains (previousSetup.outputDeviceName))
            setup.outputDeviceName = previousSetup.outputDeviceName;
    }

    // The input to record from ("" closes it). Opening one may ask for microphone access.
    if (change["input"].isString())
    {
        // Channels named explicitly: JUCE's "default" input channels are as many as the engine
        // asked for at startup, which is none. Two covers a mono or stereo microphone; an
        // interface's further inputs arrive with ASIO (M5).
        setup.inputDeviceName = change["input"].toString();
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();

        if (setup.inputDeviceName.isNotEmpty())
            setup.inputChannels.setRange (0, maxInputChannels, true);

        // Remembered only when the user picks it (not when arming opens the default one).
        if (! (bool) change["automatic"])
            settings->setValue ("chosenInput", setup.inputDeviceName);
    }

    if (auto rate = number (change["sampleRate"]); ! rate.isVoid())
    {
        setup.sampleRate = (double) rate;
        settings->setValue ("chosenSampleRate", (double) rate); // the user's pick wins from now on
    }

    if (auto size = number (change["bufferSize"]); ! size.isVoid())
        setup.bufferSize = (int) size;

    // ASIO: one device is the input and the output (JUCE refuses two different ones).
    if (isSingleDeviceDriver (currentType) && setup.inputDeviceName.isNotEmpty())
        setup.inputDeviceName = setup.outputDeviceName;

    // The output pair: kept unless the device changes or the user picks another.
    if (auto pair = number (change["outputPair"]); ! pair.isVoid() && (int) pair > 0)
    {
        setup.useDefaultOutputChannels = false;
        setup.outputChannels.clear();
        setup.outputChannels.setRange ((int) pair * 2, 2, true);
    }
    else if (! pair.isVoid() || setup.outputDeviceName != previousSetup.outputDeviceName || dm.getCurrentAudioDeviceType() != previousDriver)
    {
        setup.useDefaultOutputChannels = true;
    }

    fitToSoundServer (setup, dm.getCurrentAudioDeviceType());

   #if JUCE_WINDOWS
    if (change["rawOutput"].isBool() && (bool) change["rawOutput"] != previousRaw)
    {
        juce::WasapiClasses::wasapiRawOutput = ! previousRaw;
        settings->setValue ("rawOutput", ! previousRaw);
        dm.closeAudioDevice(); // the same setup again wouldn't open it anew
    }
   #endif

    if (const auto error = dm.setAudioDeviceSetup (setup, true); error.isNotEmpty() || dm.getCurrentAudioDevice() == nullptr)
        return revert (error.isNotEmpty() ? error : juce::String ("That output couldn't be opened, so Label kept the previous one."));

    if (! deviceIsRunning())
        return revert (dm.getCurrentAudioDevice()->getName() + " opened but isn't playing any sound, so Label kept the previous output. "
                       "Another program may be using it, or its driver needs a restart (restarting the computer usually helps).");

    // The user's choice of output (not an input opened to arm a track, or a buffer size), and of its pair,
    // unless that is another device's while the chosen one is away.
    if (change["device"].isString() || change["followSystem"].isBool() || change["driver"].isString()
        || (change.hasProperty ("outputPair") && setup.outputDeviceName == chosenOutput.device))
        rememberChosenOutput();

    // The master plays through the chosen pair: Tracktion's default output is a device per pair.
    routeMasterToOutputPair (outputPairOf (dm.getAudioDeviceSetup()));

    // Persist now, not only at exit or on Tracktion's 2 s timer, so a crash doesn't forget the choice.
    engine.getDeviceManager().saveSettings();
    engine.getPropertyStorage().getPropertiesFile().saveIfNeeded();
    settings->saveIfNeeded();

    if (onOutputDeviceChanged)
        onOutputDeviceChanged();

    // Some drivers round a buffer size to one they can do (ALSA through PulseAudio turns 256 into
    // 512): say so, rather than let the choice quietly jump back in the panel.
    if (auto size = number (change["bufferSize"]); ! size.isVoid())
        if (auto* device = dm.getCurrentAudioDevice(); device != nullptr && device->getCurrentBufferSizeSamples() != (int) size)
            return makeObject ({ { "ok", true },
                                 { "note", device->getName() + " plays with " + juce::String (device->getCurrentBufferSizeSamples())
                                           + " samples: its driver doesn't do " + juce::String ((int) size) + "." } });

    return ok();
}

void DawEngine::updateLoudnessTap()
{
    auto* device = getDeviceManager().getCurrentAudioDevice();
    const auto outputs = device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 0;
    const auto wanted = device != nullptr && outputs <= LoudnessTap::maxOutputChannels;

    if (wanted == loudnessTapInstalled)
        return;

    // Only ever one tap: Tracktion prepares a new processor before it swaps it in, and two taps
    // would share the meter while the old one still plays.
    if (wanted)
        engine.getDeviceManager().setGlobalOutputAudioProcessor (std::make_unique<LoudnessTap> (loudnessMeter, outputGuard));
    else
        engine.getDeviceManager().setGlobalOutputAudioProcessor (nullptr);

    if (! wanted)
        outputGuard.turnOn(); // nothing goes through it any more: the sound is on

    loudnessTapInstalled = wanted;
}

void DawEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Fires when devices appear/disappear, the system default changes, or settings change.
    followSystemDefaultOutput();
    followChosenOutput();
    updateLoudnessTap();

    // Only tell the UI about real changes; the device manager broadcasts often.
    logOutputDevice();
    const auto description = juce::JSON::toString (describeOutputDevice(), true);

    if (description != lastDescribedDevice)
    {
        lastDescribedDevice = description;

        if (onOutputDeviceChanged)
            onOutputDeviceChanged();
    }
}

void DawEngine::tell (const juce::String& message)
{
    logLine (message);

    if (onNotice)
        onNotice (message);
    else
        startupNotice = message; // the window isn't up yet
}

void DawEngine::rememberChosenOutput()
{
    auto& dm = getDeviceManager();
    chosenOutput = {};

    if (! followSystemOutput && dm.getCurrentAudioDevice() != nullptr && ! isSingleDeviceDriver (dm.getCurrentDeviceTypeObject()))
    {
        chosenOutput.driver = dm.getCurrentAudioDeviceType();
        chosenOutput.device = dm.getAudioDeviceSetup().outputDeviceName;
        chosenOutput.pair = outputPairOf (dm.getAudioDeviceSetup());
    }

    settings->setValue ("chosenOutputDriver", chosenOutput.driver);
    settings->setValue ("chosenOutput", chosenOutput.device);
    settings->setValue ("chosenOutputPair", chosenOutput.pair);
}

bool DawEngine::isRecording()
{
    for (auto* transport : te::TransportControl::getAllActiveTransports (engine))
        if (transport->isRecording())
            return true;

    return false;
}

bool DawEngine::goBackTo (const devices::ChosenOutput& chosen)
{
    auto& dm = getDeviceManager();
    const auto driverBefore = dm.getCurrentAudioDeviceType();
    const auto before = dm.getAudioDeviceSetup();

    if (driverBefore != chosen.driver)
        dm.setCurrentAudioDeviceType (chosen.driver, true);

    auto setup = dm.getAudioDeviceSetup();
    setup.outputDeviceName = chosen.device;
    setup.useDefaultOutputChannels = chosen.pair == 0;
    if (chosen.pair > 0)
    {
        setup.outputChannels.clear();
        setup.outputChannels.setRange (chosen.pair * 2, 2, true);
    }
    fitToSoundServer (setup, chosen.driver);

    const auto opened = dm.setAudioDeviceSetup (setup, true).isEmpty() && deviceIsRunning();

    if (! opened)
    {
        if (dm.getCurrentAudioDeviceType() != driverBefore)
            dm.setCurrentAudioDeviceType (driverBefore, true);
        dm.setAudioDeviceSetup (before, true);
    }

    routeMasterToOutputPair (outputPairOf (dm.getAudioDeviceSetup()));
    return opened;
}

void DawEngine::followChosenOutput()
{
    auto& dm = getDeviceManager();

    if (followSystemOutput || chosenOutput.device.isEmpty())
        return;

    juce::AudioIODeviceType* type = nullptr;
    for (auto* t : dm.getAvailableDeviceTypes())
        if (t->getTypeName() == chosenOutput.driver)
            type = t;

    if (type == nullptr || isSingleDeviceDriver (type))
        return;

    type->scanForDevices();
    const auto isThere = type->getDeviceNames (false).contains (chosenOutput.device);
    const auto plays = dm.getCurrentAudioDevice() != nullptr && dm.getCurrentAudioDeviceType() == chosenOutput.driver
                       && dm.getAudioDeviceSetup().outputDeviceName == chosenOutput.device;

    // Another device would end the take: after it, then (checkForStall).
    goBackAfterRecording = isThere && ! plays && isRecording();
    if (goBackAfterRecording)
        return;

    using Next = devices::ChosenOutput::Next;
    switch (chosenOutput.next (isThere, plays))
    {
        case Next::nothing:
            break;

        case Next::sayGone:
            tell (dm.getCurrentAudioDevice() != nullptr
                      ? chosenOutput.device + " isn't connected any more. Label plays through " + dm.getCurrentAudioDevice()->getName() + " until it's back."
                      : chosenOutput.device + " isn't connected any more, so there is no sound until it's back.");
            break;

        case Next::sayBack:
            tell ("Label plays through " + chosenOutput.device + " again.");
            break;

        case Next::goBack:
        {
            const auto playing = playingTransports(); // the song plays on, as when the system's output changes

            // Listed but not ready to play (Bluetooth, just connected): it stays with the sound there was.
            if (! goBackTo (chosenOutput))
                logLine ("couldn't go back to " + chosenOutput.device);

            resumePlayback (playing);
            break;
        }
    }
}

void DawEngine::followSystemDefaultOutput()
{
    if (! followSystemOutput)
        return;

    auto& dm = getDeviceManager();
    auto* type = dm.getCurrentDeviceTypeObject();

    // ASIO has no system default to follow: the user picks the interface.
    if (type == nullptr || isSingleDeviceDriver (type))
        return;

    type->scanForDevices();
    const auto names = type->getDeviceNames (false);
    const auto defaultIndex = type->getDefaultDeviceIndex (false);

    if (! juce::isPositiveAndBelow (defaultIndex, names.size()))
        return;

    auto setup = dm.getAudioDeviceSetup();
    const auto& systemDefault = names[defaultIndex];

    if (setup.outputDeviceName == systemDefault && dm.getCurrentAudioDevice() != nullptr)
        return;

    // Keep the user's rate and buffer size (JUCE picks the nearest the new device supports).
    setup.outputDeviceName = systemDefault;
    setup.useDefaultOutputChannels = true;
    fitToSoundServer (setup, dm.getCurrentAudioDeviceType());

    const auto playing = playingTransports(); // headphones plugged in mid-song: keep playing

    if (const auto error = dm.setAudioDeviceSetup (setup, true); error.isNotEmpty())
        DBG ("Could not switch to system default output: " << error);

    resumePlayback (playing);
}

bool DawEngine::runsInsideLabel (const juce::String& pluginId) const
{
    return juce::StringArray::fromLines (settings->getValue ("pluginsInsideLabel")).contains (pluginId);
}

void DawEngine::setRunsInsideLabel (const juce::String& pluginId, bool inside)
{
    auto ids = juce::StringArray::fromLines (settings->getValue ("pluginsInsideLabel"));
    ids.removeEmptyStrings();

    if (inside)
        ids.addIfNotAlreadyThere (pluginId);
    else
        ids.removeString (pluginId);

    settings->setValue ("pluginsInsideLabel", ids.joinIntoString ("\n"));
}

} // namespace label
