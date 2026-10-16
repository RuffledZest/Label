#include "bridge/Bridge.h"
#include "dsp/TestTone.h"

namespace label
{

namespace
{
    constexpr int meterRateHz = 30;

    juce::var makeObject (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* object = new juce::DynamicObject();

        for (const auto& [key, value] : fields)
            object->setProperty (key, value);

        return juce::var (object);
    }

    juce::var error (const juce::String& message)
    {
        return makeObject ({ { "ok", false }, { "error", message } });
    }
}

Bridge::Bridge (juce::AudioDeviceManager& dm, TestTone& t)
    : deviceManager (dm), tone (t)
{
}

Bridge::~Bridge()
{
    stopTimer();
}

juce::WebBrowserComponent::Options Bridge::addTo (juce::WebBrowserComponent::Options options)
{
    return options.withNativeFunction ("label_invoke", [this] (const juce::Array<juce::var>& args, auto complete)
    {
        complete (args.isEmpty() ? error ("missing command") : handle (args.getReference (0)));
    });
}

void Bridge::attach (juce::WebBrowserComponent& browser)
{
    webView = &browser;
    startTimerHz (meterRateHz);
}

juce::var Bridge::handle (const juce::var& command)
{
    const auto type = command["type"].toString();

    if (type == "app.info")
    {
        return makeObject ({ { "ok", true },
                             { "name", LABEL_PRODUCT_NAME },
                             { "version", LABEL_PRODUCT_VERSION },
                             { "audio", describeAudioDevice() } });
    }

    if (type == "ui.ready")
    {
        if (onUiReady)
            onUiReady();

        return makeObject ({ { "ok", true } });
    }

    if (type == "tone.set")
    {
        tone.setEnabled ((bool) command["on"]);
        return makeObject ({ { "ok", true }, { "on", tone.isEnabled() } });
    }

    return error ("unknown command: " + type);
}

juce::var Bridge::describeAudioDevice() const
{
    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        return {};

    const auto sampleRate = device->getCurrentSampleRate();
    const auto latencySamples = device->getOutputLatencyInSamples() + device->getCurrentBufferSizeSamples();

    return makeObject ({ { "driver", device->getTypeName() },
                         { "device", device->getName() },
                         { "sampleRate", sampleRate },
                         { "bufferSize", device->getCurrentBufferSizeSamples() },
                         { "outputLatencyMs", sampleRate > 0 ? 1000.0 * latencySamples / sampleRate : 0.0 } });
}

void Bridge::timerCallback()
{
    const auto peak = tone.takePeak();

    // Stay quiet while silent; send one final zero so the meter can fall to rest.
    if (webView == nullptr || (peak == 0.0f && lastSentPeak == 0.0f))
        return;

    lastSentPeak = peak;
    webView->emitEventIfBrowserIsVisible ("label.meter", makeObject ({ { "peak", peak } }));
}

} // namespace label
