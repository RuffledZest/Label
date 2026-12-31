#include "bridge/Bridge.h"
#include "bridge/EventScript.h"
#include "bridge/Links.h"
#include "bridge/ProblemReport.h"

#ifndef LABEL_PRODUCT_REPOSITORY
 #define LABEL_PRODUCT_REPOSITORY ""
#endif
#include "daw/AppFolders.h"
#include "daw/DawEngine.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Session.h"
#include "daw/UiLanguage.h"
#include "daw/UiSize.h"

namespace label
{

namespace
{
    constexpr int tickRateHz = 30;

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

Bridge::Bridge (DawEngine& d)
    : daw (d)
{
    daw.onOutputDeviceChanged = [this] { emit ("audio.device", daw.describeOutputDevice()); };
    daw.onNotice = [this] (const juce::String& message) { emit ("app.notice", makeObject ({ { "message", message } })); };
    daw.onOutputGuard = [this] (bool off) { emit ("audio.guard", makeObject ({ { "off", off } })); };
    daw.onDelayClick = [this] (int number, double agoMs) { emit ("audio.delayClicked", makeObject ({ { "number", number }, { "agoMs", agoMs }, { "periodMs", sounddelay::Click::periodMs } })); };
}

Bridge::~Bridge()
{
    daw.onOutputDeviceChanged = nullptr;
    daw.onNotice = nullptr;
    daw.onOutputGuard = nullptr;
    daw.onDelayClick = nullptr;
    daw.setDelayClick (false);
    stopTimer();
}

void Bridge::setSession (Session* s)
{
    session = s;
}

juce::WebBrowserComponent::Options Bridge::addTo (juce::WebBrowserComponent::Options options)
{
    return options
        .withInitialisationData ("language", uilanguage::get (daw.getSettings())) // read by ui/src/main.tsx
        .withInitialisationData ("size", uisize::get (daw.getSettings()))
        .withNativeFunction ("label_invoke", [this] (const juce::Array<juce::var>& args, auto complete)
        {
            if (args.isEmpty())
                return complete (error ("missing command"));

            handle (args.getReference (0), std::move (complete));
        })
        .withEventListener ("label.drop", [this] (const juce::var& payload)
        {
            if (session != nullptr)
                session->handleDrop (payload);
        });
}

void Bridge::attach (juce::WebBrowserComponent& browser)
{
    webView = &browser;
    startTimerHz (tickRateHz);
}

void Bridge::emit (const juce::Identifier& event, const juce::var& payload)
{
    if (webView != nullptr)
        webView->emitEventIfBrowserIsVisible (event, payload);
}

void Bridge::emitJson (const juce::Identifier& event, const juce::String& json)
{
    // As emitEventIfBrowserIsVisible: nothing while the window keeps its WebView hidden.
    if (webView != nullptr && webView->isVisible())
        webView->evaluateJavascript (bridge::eventScript (event.toString(), json));
}

void Bridge::handle (const juce::var& command, std::function<void (juce::var)> reply)
{
    const auto type = command["type"].toString();

    if (type == "app.info")
    {
        juce::Array<juce::var> presets;
        for (const auto& p : instruments::presets())
            presets.add (makeObject ({ { "id", p.id }, { "name", p.name }, { "group", p.group } }));

        juce::Array<juce::var> effectTypes;
        for (const auto& e : effects::list())
            effectTypes.add (makeObject ({ { "id", e.id }, { "name", e.name }, { "midi", e.midi } }));

        return reply (makeObject ({ { "ok", true },
                                    { "effects", effectTypes },
                                    { "name", LABEL_PRODUCT_NAME },
                                    { "version", LABEL_PRODUCT_VERSION },
                                    { "repository", LABEL_PRODUCT_REPOSITORY },
                                    { "community", LABEL_PRODUCT_COMMUNITY },
                                    { "audio", daw.describeOutputDevice() },
                                    { "instrumentPresets", presets } }));
    }

    if (type == "app.problemDetails")
    {
        const auto crash = problemreport::lastCrash (localDataFolder().getChildFile ("Crashes"), juce::Time::getCurrentTime());
        return reply (makeObject ({ { "ok", true },
                                    { "system", problemreport::system (daw.describeOutputDevice()) },
                                    { "crash", crash.text.isEmpty() ? juce::var() : makeObject ({ { "time", crash.time.toISO8601 (true) }, { "text", crash.text } }) } }));
    }

    // The Help menu's links (the project, its privacy and licence pages, its Discord server) in the
    // user's browser, and no others: see bridge/Links.h.
    if (type == "app.openLink")
    {
        const auto url = command["url"].toString();

        if (! links::isProjectPage (url, LABEL_PRODUCT_REPOSITORY) && ! links::isCommunityPage (url, LABEL_PRODUCT_COMMUNITY))
            return reply (error ("Label only opens its own project pages."));

        return reply (juce::URL (url).launchInDefaultBrowser() ? makeObject ({ { "ok", true } })
                                                                : error ("Couldn't open the browser."));
    }

    if (type == "audio.options")
        return reply (makeObject ({ { "ok", true }, { "options", daw.describeDeviceOptions() } }));

    if (type == "audio.set")
        return reply (daw.applyDeviceSettings (command));

    if (type == "audio.turnOn")
    {
        daw.getOutputGuard().turnOn();
        return reply (makeObject ({ { "ok", true } }));
    }

    if (type == "audio.setDelay")
    {
        daw.setSoundDelay (command["ms"].isVoid() ? std::optional<double>() : std::optional<double> ((double) command["ms"]));
        return reply (makeObject ({ { "ok", true } }));
    }

    if (type == "audio.delayClick")
    {
        if ((bool) command["on"] && daw.getDeviceManager().getCurrentAudioDevice() == nullptr)
            return reply (error ("There is no sound output to measure."));

        daw.setDelayClick ((bool) command["on"]);
        return reply (makeObject ({ { "ok", true } }));
    }

    if (type == "audio.showPanel")
        return reply (daw.showControlPanel() ? makeObject ({ { "ok", true } })
                                             : error ("This driver has no settings window of its own."));

    if (type == "ui.ready")
    {
        uiReady = true;
        daw.setDelayClick (false); // a page that loads again isn't calibrating

        if (onUiReady)
            onUiReady();

        // What launch found about the audio device (e.g. the saved one didn't play).
        if (const auto notice = daw.takeStartupNotice(); notice.isNotEmpty())
            emit ("app.notice", makeObject ({ { "message", notice } }));

        return reply (makeObject ({ { "ok", true } }));
    }

    if (session == nullptr)
        return reply (error ("The engine isn't ready yet."));

    session->handle (type, command, std::move (reply));
}

void Bridge::timerCallback()
{
    if (session == nullptr)
        return;

    if (auto tick = session->tick(); ! tick.isVoid())
        emit ("transport.tick", tick);
}

} // namespace label
