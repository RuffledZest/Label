#include "daw/DawEngine.h"

namespace label
{

namespace
{
    /** Engine-wide behaviour switches for Label. */
    struct LabelEngineBehaviour final : te::EngineBehaviour
    {
        // Nothing records until M5; opening inputs would also prompt for the microphone.
        bool shouldOpenAudioInputByDefault() override { return false; }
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

DawEngine::DawEngine()
    : settings (openSettings()),
      engine (LABEL_PRODUCT_NAME, nullptr, std::make_unique<LabelEngineBehaviour>())
{
   #if JUCE_WINDOWS
    // Settings from an earlier run may name another driver; Label uses WASAPI until ASIO lands (M5).
    if (getDeviceManager().getCurrentAudioDeviceType() != "Windows Audio")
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

    // Keep the user's buffer size; let the new device pick its own native rate.
    setup.outputDeviceName = systemDefault;
    setup.sampleRate = 0;
    setup.useDefaultOutputChannels = true;

    if (const auto error = dm.setAudioDeviceSetup (setup, true); error.isNotEmpty())
        DBG ("Could not switch to system default output: " << error);
}

} // namespace label
