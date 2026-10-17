#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

TEST_CASE ("every built-in effect can be created and describes its parameters")
{
    auto song = Project::createUntitled (engine());

    for (const auto& type : effects::list())
    {
        CAPTURE (type.id);
        auto plugin = effects::create (song->getEdit(), type.id);
        REQUIRE (plugin != nullptr);

        const auto d = effects::describe (*plugin);
        CHECK (d["name"].toString() == type.name);
        CHECK ((bool) d["enabled"]);
        CHECK (d["params"].size() > 0);

        for (const auto& p : *d["params"].getArray())
        {
            CHECK ((float) p["min"] <= (float) p["value"]);
            CHECK ((float) p["value"] <= (float) p["max"]);
            CHECK (p["id"].toString().isNotEmpty());
        }
    }

    CHECK (effects::create (song->getEdit(), "no-such-effect") == nullptr);
}

TEST_CASE ("parameters are set by id and clamped to their range")
{
    auto song = Project::createUntitled (engine());
    auto reverb = effects::create (song->getEdit(), "reverb");
    REQUIRE (reverb != nullptr);

    auto* first = reverb->getAutomatableParameters()[0];
    const auto range = first->getValueRange();

    CHECK (effects::setParameter (*reverb, first->paramID, range.getEnd() + 100.0f));
    CHECK (first->getCurrentValue() == doctest::Approx (range.getEnd()));
    CHECK_FALSE (effects::setParameter (*reverb, "not-a-parameter", 1.0f));
}

TEST_CASE ("the limiter keeps a hot signal below full scale")
{
    // Without a limiter this signal would hit full scale (the 24-bit render clips at 0 dBFS).
    auto render = []
    {
        TempFolder temp;
        auto song = Project::createUntitled (engine());
        juce::StringArray errors;
        REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Hot.wav"), 1.0, 220.0, 0.9f) }, nullptr, {}, errors).size() == 1);

        auto* track = te::getAudioTracks (song->getEdit())[0];
        track->getVolumePlugin()->setVolumeDb (6.0f); // push it ~5 dB over full scale

        auto& master = song->getEdit().getMasterPluginList();
        master.insertPlugin (effects::create (song->getEdit(), "limiter"), master.size(), nullptr);

        const auto out = temp.dir.getChildFile ("out.wav");
        REQUIRE (te::Renderer::renderToFile (song->getEdit(), out, false));

        const auto audio = readAudio (out);
        // Skip the first 20 ms: a compressor-style limiter needs a moment to catch the first peak.
        return audio.getMagnitude ((int) (0.02 * 48000), audio.getNumSamples() - (int) (0.02 * 48000));
    };

    const auto limitedDb = juce::Decibels::gainToDecibels (render());
    MESSAGE ("limited peak " << limitedDb << " dBFS (ceiling -1)");
    CHECK (limitedDb <= -0.99f); // never above the ceiling
    CHECK (limitedDb > -2.0f);   // and not pulled far below it
}

TEST_CASE ("the limiter reports its look-ahead as latency, so tracks stay in time")
{
    auto song = Project::createUntitled (engine());
    auto limiter = effects::create (song->getEdit(), "limiter");
    REQUIRE (limiter != nullptr);
    CHECK (limiter->getLatencySeconds() == doctest::Approx (0.0015));
}

TEST_CASE ("master and track effects, with their settings, survive save and reopen")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();

    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto delay = effects::create (edit, "delay");
    instruments::appendUserPlugin (*track, delay);
    auto* delayParam = delay->getAutomatableParameters()[0];
    const auto delayRange = delayParam->getValueRange();
    const auto delayValue = delayRange.getStart() + delayRange.getLength() * 0.25f;
    REQUIRE (effects::setParameter (*delay, delayParam->paramID, delayValue));
    delay->setEnabled (false);

    auto& master = edit.getMasterPluginList();
    master.insertPlugin (effects::create (edit, "limiter"), master.size(), nullptr);

    const auto json = song->toJson();
    CHECK (json["master"]["plugins"].size() == 1);
    CHECK (json["tracks"][0]["plugins"].size() == 1);
    CHECK_FALSE ((bool) json["tracks"][0]["plugins"][0]["enabled"]);

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());

    auto& e2 = reopened->getEdit();
    REQUIRE (e2.getMasterPluginList().size() == 1);
    CHECK (effects::describe (*e2.getMasterPluginList()[0])["name"].toString() == "Limiter");

    auto plugins = instruments::userPlugins (*te::getAudioTracks (e2)[0]);
    REQUIRE (plugins.size() == 1);
    CHECK_FALSE (plugins[0]->isEnabled());
    CHECK (plugins[0]->getAutomatableParameters()[0]->getCurrentValue() == doctest::Approx (delayValue));
}
