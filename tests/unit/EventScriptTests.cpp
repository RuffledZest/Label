// Events sent to the page as JSON text the engine already made (engine/bridge/EventScript.h):
// the same script JUCE's emitEventIfBrowserIsVisible makes for the same payload, in one pass.
#include "TestHelpers.h"
#include "bridge/EventScript.h"

namespace
{
    // What JUCE 8 builds for an event (WebBrowserComponent::Impl::emitEvent), kept as written there.
    juce::String juceScript (const juce::String& eventId, const juce::var& payload)
    {
        const auto objectAsString = juce::JSON::toString (payload, true);
        const auto escaped = objectAsString.replace ("\\", "\\\\").replace ("'", "\\'");
        return "window.__JUCE__.backend.emitByBackend(" + eventId.quoted() + ", " + escaped.quoted ('\'') + ");";
    }

    // The text a '...' JavaScript literal holds: each \x stands for x (the only escapes made).
    juce::String unquoteLiteral (const juce::String& script)
    {
        const auto open = script.indexOf ("'");
        const auto close = script.lastIndexOf ("'");
        const auto body = script.substring (open + 1, close).toStdString();

        std::string text;
        for (size_t i = 0; i < body.size(); ++i)
        {
            if (body[i] == '\\')
                ++i;
            text += body[i];
        }
        return juce::String::fromUTF8 (text.data(), (int) text.size());
    }

    juce::var songLike (int tracks)
    {
        juce::Array<juce::var> list;
        for (int i = 0; i < tracks; ++i)
        {
            auto* t = new juce::DynamicObject();
            t->setProperty ("name", "Rock 'n' Roll " + juce::String (i));
            t->setProperty ("path", "C:\\Users\\Someone\\Music\\Song " + juce::String (i) + ".label\\audio\\take.wav");
            t->setProperty ("lyric", juce::String::fromUTF8 ("さくら \"line\"\nnext\ttab \\ end"));
            t->setProperty ("volumeDb", -3.5 * i);
            t->setProperty ("clips", juce::Array<juce::var> { 1, 2.5, juce::var(), true });
            list.add (juce::var (t));
        }
        auto* song = new juce::DynamicObject();
        song->setProperty ("path", juce::var());
        song->setProperty ("tracks", list);
        return juce::var (song);
    }
}

TEST_CASE ("An event sent as JSON text makes the same script JUCE makes from the payload")
{
    for (const auto& payload : { songLike (0), songLike (1), songLike (40),
                                 juce::JSON::parse (R"({"a":"it's","b":"back\\slash","c":"'\\'"})") })
    {
        const auto text = juce::JSON::toString (payload, true);
        const auto script = label::bridge::eventScript ("project.state", text);

        CHECK (script == juceScript ("project.state", payload));

        // And the page gets the text back, so JSON.parse gives the payload.
        CHECK (unquoteLiteral (script) == text);
        CHECK (juce::JSON::toString (juce::JSON::parse (unquoteLiteral (script)), true) == text);
    }
}

TEST_CASE ("A big song's state escapes in one pass")
{
    // ~2 MB with tens of thousands of backslashes and quotes: String::replace copies the whole
    // text for each one; this is one walk over it, so it finishes at once.
    const auto text = juce::JSON::toString (songLike (8000), true);
    REQUIRE (text.getNumBytesAsUTF8() > 1'500'000);

    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto script = label::bridge::eventScript ("project.state", text);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - started;

    CHECK (unquoteLiteral (script) == text);
    // Generous: it takes a few ms; the quadratic escape took minutes on text like this.
    CHECK (ms < 2000.0);
}
