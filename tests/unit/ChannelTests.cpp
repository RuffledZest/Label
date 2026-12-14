// A channel strip's input stage and send taps (mixing step 1, daw/Channel): input trim and phase
// invert before the inserts, pre-fader sends, undo, and saving and reopening.
#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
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
    /** A song with two audio tracks playing the same sine (0.25 peak), plus a bus. */
    struct ChannelSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::AudioTrack* a = nullptr;
        te::AudioTrack* b = nullptr;
        te::AudioTrack* bus = nullptr;

        ChannelSong()
        {
            auto& edit = song->getEdit();
            const auto sine = writeSine (temp.dir.getChildFile ("Sine.wav"), 1.0, 220.0, 0.25f);
            juce::StringArray errors;
            REQUIRE (song->importAudio ({ sine }, nullptr, {}, errors).size() == 1);
            a = te::getAudioTracks (edit)[0];

            auto second = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            b = second.get();
            REQUIRE (b->insertWaveClip ("Sine", sine, { { {}, tracktion::TimePosition::fromSeconds (1.0) }, {} }, false) != nullptr);

            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            sends::makeBus (*track, sends::nextFreeBus (edit));
            bus = track.get();
            // Tracktion sorts a track's clips a moment after one is added, as an undo step: let it
            // happen now, or it lands in the middle of a test and throws away the redo history.
            juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
            edit.getUndoManager().clearUndoHistory();
        }

        float renderPeak()
        {
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.tailSeconds = 0.0;
            bool done = false;
            exporter.start (song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File)
            {
                CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
                done = true;
            });
            REQUIRE (waitFor ([&] { return done; }, 30000));
            const auto audio = readAudio (out);
            // Past the first block, where a ramp may still be moving.
            return audio.getMagnitude (0, 4800, audio.getNumSamples() - 4800);
        }
    };
}

TEST_CASE ("channel: trim and phase invert sit before the inserts and aren't inserts themselves")
{
    ChannelSong s;
    s.b->setMute (true);
    const auto dry = s.renderPeak();
    CHECK (dry == doctest::Approx (0.25f).epsilon (0.05));

    // Nothing changed yet: no input stage, 0 dB, not inverted.
    CHECK (channel::inputOf (*s.a) == nullptr);
    CHECK (channel::trimDbOf (*s.a) == 0.0f);
    CHECK_FALSE (channel::isInverted (*s.a));

    // Made at the start of the chain (an audio track: first; a bus: after its return), and not
    // listed as an insert; an effect added later goes after it.
    auto* input = channel::ensureInput (*s.a);
    REQUIRE (input != nullptr);
    CHECK (s.a->pluginList.indexOf (input) == 0);
    CHECK (channel::ensureInput (*s.a) == input); // only one
    CHECK (instruments::userPlugins (*s.a).isEmpty());
    auto eq = effects::create (s.song->getEdit(), "eq");
    REQUIRE (eq != nullptr);
    instruments::appendUserPlugin (*s.a, eq);
    CHECK (s.a->pluginList.indexOf (eq.get()) == 1);
    auto* busInput = channel::ensureInput (*s.bus);
    REQUIRE (busInput != nullptr);
    CHECK (s.bus->pluginList.indexOf (busInput) == 1);
    CHECK (dynamic_cast<te::AuxReturnPlugin*> (s.bus->pluginList[0]) != nullptr);

    // Trim -6 dB halves the level; it's a lane like the fader.
    input->trimParam->setParameter (-6.0f, juce::sendNotificationSync);
    CHECK (juce::Decibels::gainToDecibels (s.renderPeak() / dry) == doctest::Approx (-6.0).epsilon (0.03));
    CHECK (automation::parametersOf (*s.a).contains (input->trimParam.get()));
    CHECK (automation::find (s.song->getEdit(), automation::keyOf (*input->trimParam)) == input->trimParam.get());
    CHECK (automation::describe (*s.a)["trim"].toString() == automation::keyOf (*input->trimParam));
    input->trimParam->setParameter (0.0f, juce::sendNotificationSync);

    // Inverted against an identical track: they cancel.
    s.b->setMute (false);
    CHECK (s.renderPeak() == doctest::Approx (0.5f).epsilon (0.05));
    auto& um = s.song->getEdit().getUndoManager();
    um.beginNewTransaction();
    channel::setInverted (*s.a, true, &um);
    CHECK (channel::isInverted (*s.a));
    CHECK (s.renderPeak() < 0.001f);

    // One undo puts the phase back.
    um.undo();
    CHECK_FALSE (channel::isInverted (*s.a));
    CHECK (s.renderPeak() == doctest::Approx (0.5f).epsilon (0.05));

    // Turning invert off on a track that never had an input stage makes none.
    channel::setInverted (*s.b, false, &um);
    CHECK (channel::inputOf (*s.b) == nullptr);
}

TEST_CASE ("channel: a pre-fader send keeps sending with the fader down; undo puts it after the fader again")
{
    ChannelSong s;
    s.b->setMute (true);
    auto* send = sends::addSend (*s.a, 0, 0.0f);
    REQUIRE (send != nullptr);
    CHECK_FALSE (channel::isPreFader (*send));

    s.a->getVolumePlugin()->setVolumeDb (-100.0f);
    CHECK (s.renderPeak() < 0.001f); // post-fader: silent with the fader down

    auto& um = s.song->getEdit().getUndoManager();
    um.beginNewTransaction();
    channel::setPreFader (*send, true, &um);
    CHECK (channel::isPreFader (*send));
    CHECK (sends::sendsOf (*s.a).contains (send));
    CHECK (s.renderPeak() == doctest::Approx (0.25f).epsilon (0.05)); // only the bus: the send's full level

    // A new effect goes before the pre-fader send, so the send hears it.
    auto eq = effects::create (s.song->getEdit(), "eq");
    instruments::appendUserPlugin (*s.a, eq);
    CHECK (s.a->pluginList.indexOf (eq.get()) < s.a->pluginList.indexOf (send));

    um.beginNewTransaction();
    channel::setPreFader (*send, false, &um);
    CHECK_FALSE (channel::isPreFader (*send));
    CHECK (s.a->pluginList.indexOf (send) > s.a->pluginList.indexOf (s.a->getVolumePlugin()));
    um.undo();
    CHECK (channel::isPreFader (*send));

    // Setting what it already is changes nothing (no move).
    const auto order = s.a->pluginList.indexOf (send);
    um.beginNewTransaction();
    channel::setPreFader (*send, true, &um);
    CHECK (channel::isPreFader (*send));
    CHECK (s.a->pluginList.indexOf (send) == order);
}

TEST_CASE ("channel: trim, invert, a trim lane and pre-fader sends are saved and reopened")
{
    ChannelSong s;
    auto& edit = s.song->getEdit();
    auto* input = channel::ensureInput (*s.a);
    REQUIRE (input != nullptr);
    input->trimParam->setParameter (4.5f, juce::sendNotificationSync);
    channel::setInverted (*s.a, true, nullptr);
    REQUIRE (automation::setPoints (*input->trimParam, juce::Array<juce::var> { 0.0, -3.0, 0.0, 1.0, 3.0, 0.0 }, nullptr));
    auto* send = sends::addSend (*s.b, 0, -6.0f);
    channel::setPreFader (*send, true, nullptr);

    const auto json = format::write (edit, s.temp.dir);
    CHECK ((double) json["tracks"][0]["trimDb"] == doctest::Approx (4.5));
    CHECK ((bool) json["tracks"][0]["invert"]);
    CHECK_FALSE (json["tracks"][1].hasProperty ("trimDb"));
    CHECK_FALSE (json["tracks"][1].hasProperty ("invert"));
    CHECK ((bool) json["tracks"][1]["sends"][0]["pre"]);

    auto copy = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (juce::JSON::parse (juce::JSON::toString (json)), copy->getEdit(), s.temp.dir, warnings).wasOk());
    const auto tracks = te::getAudioTracks (copy->getEdit());
    REQUIRE (tracks.size() == 3);
    auto* copiedInput = channel::inputOf (*tracks[0]);
    REQUIRE (copiedInput != nullptr);
    CHECK (copiedInput->trimDb.get() == doctest::Approx (4.5f));
    CHECK (channel::isInverted (*tracks[0]));
    CHECK (juce::JSON::toString (automation::pointsOf (*copiedInput->trimParam)) == juce::JSON::toString (automation::pointsOf (*input->trimParam)));
    CHECK (channel::inputOf (*tracks[1]) == nullptr); // never trimmed: no input stage
    REQUIRE (sends::sendsOf (*tracks[1]).size() == 1);
    CHECK (channel::isPreFader (*sends::sendsOf (*tracks[1])[0]));
    CHECK (instruments::userPlugins (*tracks[0]).isEmpty());
}

TEST_CASE ("channel: an instrument track's input stage goes after the instrument")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");
    auto synth = instruments::create (edit, instruments::presets()[0].id);
    REQUIRE (synth != nullptr);
    instruments::appendUserPlugin (*track, synth);
    REQUIRE (track->pluginList.indexOf (synth.get()) == 0);

    auto* input = channel::ensureInput (*track, 3.0f);
    REQUIRE (input != nullptr);
    CHECK (track->pluginList.indexOf (input) == 1);
    CHECK (input->trimDb.get() == doctest::Approx (3.0f)); // made at the value asked for
    CHECK (input->trimParam->getCurrentValue() == doctest::Approx (3.0f));
}

TEST_CASE ("channel: undo and redo of the step that made the input stage bring back its value")
{
    ChannelSong s;
    auto& um = s.song->getEdit().getUndoManager();
    um.beginNewTransaction ("Track Trim");
    REQUIRE (channel::ensureInput (*s.a, -4.5f) != nullptr);

    um.undo();
    CHECK (channel::inputOf (*s.a) == nullptr);
    // Tracktion's plugin cache lets go of the removed plugin after a moment: redo must not need it.
    REQUIRE (um.canRedo());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
    REQUIRE (um.canRedo());
    um.redo();
    auto* again = channel::inputOf (*s.a);
    REQUIRE (again != nullptr);
    CHECK (again->trimParam->getCurrentValue() == doctest::Approx (-4.5f));
}
