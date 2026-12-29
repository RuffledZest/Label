#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Sends.h"

using namespace label;
using namespace label::test;

namespace
{
    /** A song with one audio track playing a sine, plus a bus. */
    struct BusSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::AudioTrack* source = nullptr;
        te::AudioTrack* bus = nullptr;

        BusSong()
        {
            juce::StringArray errors;
            REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Sine.wav"), 1.0, 220.0, 0.25f) }, nullptr, {}, errors).size() == 1);
            auto& edit = song->getEdit();
            source = te::getAudioTracks (edit)[0];

            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            sends::makeBus (*track, sends::nextFreeBus (edit));
            bus = track.get();
        }

        float renderPeak()
        {
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
            // Through Label's exporter: Tracktion's one-call Renderer::renderToFile (Edit&, File)
            // solo-isolates every track, which ignores mute.
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            bool done = false;
            exporter.start (song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
            {
                CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
                done = true;
            });
            REQUIRE (waitFor ([&] { return done; }, 30000));

            const auto audio = readAudio (out);
            return audio.getMagnitude (0, audio.getNumSamples());
        }

        float loudestStem()
        {
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.stems = true;
            bool done = false;
            exporter.start (song->getEdit(), settings, temp.dir.getNonexistentChildFile ("stems", ""), [] (float) {}, [&] (juce::Result r, juce::File)
            {
                CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
                done = true;
            });
            REQUIRE (waitFor ([&] { return done; }, 60000));

            float loudest = 0;
            for (const auto& f : exporter.files())
                if (const auto audio = readAudio (f.file); audio.getNumSamples() > 0)
                    loudest = std::max (loudest, audio.getMagnitude (0, audio.getNumSamples()));
            return loudest;
        }
    };
}

TEST_CASE ("buses get the lowest free number and are found by it")
{
    BusSong s;
    auto& edit = s.song->getEdit();

    CHECK (sends::isBus (*s.bus));
    CHECK_FALSE (sends::isBus (*s.source));
    CHECK (sends::busNumberOf (*s.bus) == 0);
    CHECK (sends::busNumberOf (*s.source) == -1);
    CHECK (sends::findBus (edit, 0) == s.bus);
    CHECK (sends::nextFreeBus (edit) == 1);

    // The return is not a "user plugin" (it isn't shown as an insert).
    CHECK (instruments::userPlugins (*s.bus).isEmpty());
}

TEST_CASE ("a send feeds the bus after the fader, and a muted track sends nothing")
{
    BusSong s;
    const auto dry = s.renderPeak();
    CHECK (dry == doctest::Approx (0.25f).epsilon (0.05));

    auto* send = sends::addSend (*s.source, 0, 0.0f);
    REQUIRE (send != nullptr);
    CHECK (instruments::userPlugins (*s.source).isEmpty()); // sends aren't inserts either
    CHECK (sends::findSend (*s.source, 0) == send);

    // Dry signal plus the same signal through the bus: about twice as loud.
    const auto withSend = s.renderPeak();
    MESSAGE ("dry " << dry << ", with send " << withSend);
    CHECK (withSend > dry * 1.8f);

    // Post-fader: pulling the source fader down silences the send too.
    s.source->getVolumePlugin()->setVolumeDb (-100.0f);
    CHECK (s.renderPeak() < 0.001f);
    s.source->getVolumePlugin()->setVolumeDb (0.0f);

    s.source->setMute (true);
    CHECK (s.renderPeak() < 0.001f);
}

TEST_CASE ("a soloed track is heard with the buses it sends to, and nobody else is")
{
    BusSong s;
    auto& edit = s.song->getEdit();
    auto quiet = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr); // empty: only its solo counts
    REQUIRE (sends::addSend (*s.source, 0, 0.0f) != nullptr);
    const auto withSend = s.renderPeak();
    REQUIRE (withSend > 0.4f);

    // Its own sound and what comes back from the bus, as without the solo.
    s.source->setSolo (true);
    CHECK (s.renderPeak() == doctest::Approx (withSend).epsilon (0.03));

    // Through a second bus the first one sends to.
    auto second = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*second, 1);
    REQUIRE (sends::addSend (*s.bus, 1, 0.0f) != nullptr);
    CHECK (s.renderPeak() > withSend * 1.4f);
    second->setMute (true);

    // A muted bus stays silent.
    s.bus->setMute (true);
    CHECK (s.renderPeak() == doctest::Approx (0.25f).epsilon (0.05));
    s.bus->setMute (false);

    // The bus's own solo: what the tracks send it, without the tracks themselves.
    s.source->setSolo (false);
    sends::setSolo (*s.bus, true);
    CHECK (s.renderPeak() == doctest::Approx (withSend - 0.25f).epsilon (0.05));
    s.source->setMute (true); // a muted one sends nothing there either
    CHECK (s.renderPeak() < 0.001f);
    s.source->setMute (false);
    sends::setSolo (*s.bus, false);

    // Another track's solo: this one is silent, in the bus too, and in the bus's stem.
    quiet->setSolo (true);
    CHECK (s.renderPeak() < 0.001f);
    CHECK (s.loudestStem() < 0.001f);
}

TEST_CASE ("an effect on the bus processes what the tracks send")
{
    BusSong s;
    sends::addSend (*s.source, 0, 0.0f);
    s.bus->getVolumePlugin()->setVolumeDb (-100.0f); // only the dry path should remain...
    const auto busMuted = s.renderPeak();
    CHECK (busMuted == doctest::Approx (0.25f).epsilon (0.05));

    s.bus->getVolumePlugin()->setVolumeDb (0.0f);
    auto limiter = effects::create (s.song->getEdit(), "limiter");
    instruments::appendUserPlugin (*s.bus, limiter);
    REQUIRE (instruments::userPlugins (*s.bus).size() == 1);
    // ...and the bus's plugin chain still starts with the return.
    CHECK (dynamic_cast<te::AuxReturnPlugin*> (s.bus->pluginList[0]) != nullptr);
    CHECK (s.renderPeak() > 0.45f);
}

TEST_CASE ("removing a bus's sends leaves other buses alone")
{
    BusSong s;
    auto& edit = s.song->getEdit();
    auto second = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*second, sends::nextFreeBus (edit));
    REQUIRE (sends::busNumberOf (*second) == 1);

    sends::addSend (*s.source, 0, -6.0f);
    sends::addSend (*s.source, 1, -6.0f);
    sends::removeSendsTo (edit, 0);

    const auto left = sends::sendsOf (*s.source);
    REQUIRE (left.size() == 1);
    CHECK (left[0]->getBusNumber() == 1);
}

TEST_CASE ("buses and sends survive save and reopen")
{
    BusSong s;
    sends::addSend (*s.source, 0, -9.0f);
    instruments::appendUserPlugin (*s.bus, effects::create (s.song->getEdit(), "reverb"));
    s.bus->setName ("Reverb Bus");

    const auto json = s.song->toJson();
    CHECK ((int) json["version"] == format::currentVersion);
    CHECK (json["tracks"][1]["kind"].toString() == "bus");
    CHECK ((int) json["tracks"][1]["bus"] == 0);
    CHECK (json["tracks"][1]["clips"].size() == 0);
    REQUIRE (json["tracks"][0]["sends"].size() == 1);
    CHECK ((int) json["tracks"][0]["sends"][0]["bus"] == 0);
    CHECK ((float) json["tracks"][0]["sends"][0]["levelDb"] == doctest::Approx (-9.0f).epsilon (0.01));

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());

    auto tracks = te::getAudioTracks (reopened->getEdit());
    REQUIRE (tracks.size() == 2);
    CHECK (sends::busNumberOf (*tracks[1]) == 0);
    CHECK (tracks[1]->getName() == "Reverb Bus");
    REQUIRE (instruments::userPlugins (*tracks[1]).size() == 1);
    REQUIRE (sends::sendsOf (*tracks[0]).size() == 1);
    CHECK (sends::sendsOf (*tracks[0])[0]->getGainDb() == doctest::Approx (-9.0f).epsilon (0.01));
}

TEST_CASE ("version 2 projects gain empty send lists when migrated")
{
    auto* track = new juce::DynamicObject();
    track->setProperty ("kind", "audio");
    track->setProperty ("plugins", juce::Array<juce::var>());
    track->setProperty ("clips", juce::Array<juce::var>());

    auto* o = new juce::DynamicObject();
    o->setProperty ("format", format::formatName);
    o->setProperty ("version", 2);
    o->setProperty ("tracks", juce::Array<juce::var> { juce::var (track) });
    juce::var json (o);

    REQUIRE (format::migrate (json).wasOk());
    CHECK ((int) json["version"] == format::currentVersion);
    CHECK (json["tracks"][0]["sends"].isArray());
    CHECK (json["tracks"][0]["sends"].size() == 0);
}

TEST_CASE ("a bus with a bad number is skipped with a warning")
{
    auto song = Project::createUntitled (engine());
    auto json = song->toJson();

    auto* bus = new juce::DynamicObject();
    bus->setProperty ("kind", "bus");
    bus->setProperty ("name", "Broken");
    bus->setProperty ("bus", 99);
    json.getDynamicObject()->setProperty ("tracks", juce::Array<juce::var> { juce::var (bus) });

    TempFolder temp;
    auto target = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, target->getEdit(), temp.dir, warnings).wasOk());
    CHECK (te::getAudioTracks (target->getEdit()).isEmpty());
    REQUIRE (warnings.size() == 1);
    CHECK (warnings[0].contains ("Broken"));
}

