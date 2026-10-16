#include "bridge/Bridge.h"
#include "daw/DawEngine.h"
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

Bridge::Bridge (DawEngine& d, TestTone& t)
    : daw (d), tone (t)
{
    daw.onOutputDeviceChanged = [this]
    {
        if (webView != nullptr)
            webView->emitEventIfBrowserIsVisible ("audio.device", daw.describeOutputDevice());
    };
}

Bridge::~Bridge()
{
    daw.onOutputDeviceChanged = nullptr;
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
                             { "audio", daw.describeOutputDevice() } });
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
