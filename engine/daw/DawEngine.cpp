#include "daw/DawEngine.h"
#include "daw/Effects.h"
#include "daw/Recording.h"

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
        juce::String getDefaultAudioRecordingFilePattern() override { return recording::takeFilePattern(); }

        // A muted track is silent everywhere, including the buses it sends to.
        bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin&) override { return false; }
    };

    std::unique_ptr<juce::PropertiesFile> openSettings()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = "Preferences";
        options.folderName = LABEL_PRODUCT_NAME;
        options.filenameSuffix = ".xml";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        options.millisecondsBeforeSaving = 500;
        return std::make_unique<juce::PropertiesFile> (options);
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
    /** Drivers offered in settings. On Windows: the three WASAPI modes (ASIO arrives in M5). */
    bool isSupportedDriver (const juce::String& typeName)
    {
       #if JUCE_WINDOWS
        return typeName.startsWith ("Windows Audio");
       #else
        juce::ignoreUnused (typeName);
        return true;
       #endif
    }

    juce::var ok()                                { return makeObject ({ { "ok", true } }); }
    juce::var fail (const juce::String& message)  { return makeObject ({ { "ok", false }, { "error", message } }); }

    juce::var number (const juce::var& v)
    {
        return (v.isDouble() || v.isInt() || v.isInt64()) ? v : juce::var();
    }
}

DawEngine::DawEngine()
    : settings (openSettings()),
      engine (LABEL_PRODUCT_NAME, nullptr, std::make_unique<LabelEngineBehaviour>())
{
    followSystemOutput = settings->getBoolValue ("followSystemOutput", true);
    effects::registerBuiltIns (engine);

   #if JUCE_WINDOWS
    // Settings from an earlier run may name another driver (e.g. DirectSound); keep to WASAPI.
    if (! isSupportedDriver (getDeviceManager().getCurrentAudioDeviceType()))
        getDeviceManager().setCurrentAudioDeviceType ("Windows Audio", true);
   #endif

    getDeviceManager().addChangeListener (this);
    followSystemDefaultOutput();
}

DawEngine::~DawEngine()
{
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

    return makeObject ({ { "driver", device->getTypeName() },
                         { "device", device->getName() },
                         { "sampleRate", sampleRate },
                         { "bufferSize", bufferSize },
                         { "outputLatencyMs", sampleRate > 0 ? 1000.0 * latencySamples / sampleRate : 0.0 },
                         { "followsSystem", followSystemOutput } });
}

juce::var DawEngine::describeDeviceOptions()
{
    auto& dm = getDeviceManager();

    juce::Array<juce::var> drivers;
    for (auto* type : dm.getAvailableDeviceTypes())
        if (isSupportedDriver (type->getTypeName()))
            drivers.add (type->getTypeName());

    juce::Array<juce::var> outputs;
    juce::String systemDefault;

    if (auto* type = dm.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        const auto names = type->getDeviceNames (false);

        for (const auto& name : names)
            outputs.add (name);

        if (const auto index = type->getDefaultDeviceIndex (false); juce::isPositiveAndBelow (index, names.size()))
            systemDefault = names[index];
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
                         { "sampleRates", rates },
                         { "bufferSizes", buffers },
                         { "current", describeOutputDevice() } });
}

juce::var DawEngine::applyDeviceSettings (const juce::var& change)
{
    auto& dm = getDeviceManager();
    const auto previousDriver = dm.getCurrentAudioDeviceType();
    const auto previousSetup = dm.getAudioDeviceSetup();

    // If a change leaves no working output, go back to what played before: never leave the user silent.
    const auto revert = [&] (const juce::String& message)
    {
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

    if (followSystemOutput)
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

    if (auto rate = number (change["sampleRate"]); ! rate.isVoid())
        setup.sampleRate = (double) rate;

    if (auto size = number (change["bufferSize"]); ! size.isVoid())
        setup.bufferSize = (int) size;

    setup.useDefaultOutputChannels = true;

    if (const auto error = dm.setAudioDeviceSetup (setup, true); error.isNotEmpty() || dm.getCurrentAudioDevice() == nullptr)
        return revert (error.isNotEmpty() ? error : juce::String ("That output couldn't be opened, so Label kept the previous one."));

    // Persist now, not only at exit or on Tracktion's 2 s timer, so a crash doesn't forget the choice.
    engine.getDeviceManager().saveSettings();
    engine.getPropertyStorage().getPropertiesFile().saveIfNeeded();
    settings->saveIfNeeded();

    if (onOutputDeviceChanged)
        onOutputDeviceChanged();

    return ok();
}

void DawEngine::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // Fires when devices appear/disappear, the Windows default changes, or settings change.
    followSystemDefaultOutput();

    // Only tell the UI about real changes; the device manager broadcasts often.
    const auto description = juce::JSON::toString (describeOutputDevice(), true);

    if (description != lastDescribedDevice)
    {
        lastDescribedDevice = description;

        if (onOutputDeviceChanged)
            onOutputDeviceChanged();
    }
}

void DawEngine::followSystemDefaultOutput()
{
    if (! followSystemOutput)
        return;

    auto& dm = getDeviceManager();
    auto* type = dm.getCurrentDeviceTypeObject();

    if (type == nullptr)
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

    if (const auto error = dm.setAudioDeviceSetup (setup, true); error.isNotEmpty())
        DBG ("Could not switch to system default output: " << error);
}

} // namespace label
