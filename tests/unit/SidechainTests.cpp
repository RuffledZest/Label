// Sidechain keys (mixing step 3, daw/Sidechain): which effects have a key input, which tracks can
// key them (not their own, nor buses their sound reaches), undo, what plays, saving and reopening.
#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Sends.h"
#include "daw/Sidechain.h"
#include "daw/Templates.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A bass (110 Hz, all 2 s) with a hard Compressor, a kick-like key track (2 kHz, the
        second second only) and a bus the bass sends to. */
    struct KeySong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::AudioTrack* bass = nullptr;
        te::AudioTrack* kick = nullptr;
        te::AudioTrack* bus = nullptr;
        te::Plugin::Ptr compressor;

        KeySong()
        {
            auto& edit = song->getEdit();
            const auto add = [&] (const char* name, double hz, double start, double length)
            {
                auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
                const auto file = writeSine (temp.dir.getChildFile (juce::String (name) + ".wav"), length, hz, 0.5f);
                const auto from = tracktion::TimePosition::fromSeconds (start);
                REQUIRE (track->insertWaveClip (name, file, { { from, from + tracktion::TimeDuration::fromSeconds (length) }, {} }, false) != nullptr);
                track->setName (name);
                return track.get();
            };
            bass = add ("Bass", 110.0, 0.0, 2.0);
            kick = add ("Kick", 2000.0, 1.0, 1.0);

            bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            sends::makeBus (*bus, sends::nextFreeBus (edit));
            sends::addSend (*bass, sends::busNumberOf (*bus), -100.0f); // reaches the bus, adds nothing audible

            compressor = effects::create (edit, "compressor");
            REQUIRE (compressor != nullptr);
            instruments::appendUserPlugin (*bass, compressor);
            for (auto [id, value] : std::initializer_list<std::pair<const char*, float>> { { "threshold", -40.0f }, { "ratio", 20.0f }, { "attack", 0.3f }, { "release", 10.0f } })
                compressor->getAutomatableParameterByID (id)->setParameter (value, juce::sendNotificationSync);

            juce::MessageManager::getInstance()->runDispatchLoopUntil (500); // let Tracktion settle
            edit.getUndoManager().clearUndoHistory();
        }

        juce::AudioBuffer<float> render()
        {
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.sampleRate = rate;
            settings.tailSeconds = 0.0;
            bool done = false;
            juce::File written;
            exporter.start (song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
            REQUIRE (waitFor ([&] { return done; }, 30000));
            return readAudio (written);
        }
    };

    /** The level of one frequency (Goertzel) in channel 0 between two times: the bass alone,
        whatever the key track adds at 2 kHz. */
    double levelAt (const juce::AudioBuffer<float>& audio, double hz, double from, double to)
    {
        const auto a = (int) (from * rate), b = juce::jmin (audio.getNumSamples(), (int) (to * rate));
        const auto coefficient = 2.0 * std::cos (juce::MathConstants<double>::twoPi * hz / rate);
        double s1 = 0, s2 = 0;
        for (int i = a; i < b; ++i)
        {
            const auto s0 = audio.getSample (0, i) + coefficient * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        return std::sqrt (s1 * s1 + s2 * s2 - coefficient * s1 * s2) / juce::jmax (1, b - a);
    }
}

TEST_CASE ("sidechain: the Compressor has a key input; its own track and buses its sound reaches can't key it")
{
    KeySong s;
    CHECK (sidechain::hasKey (*s.compressor));
    auto eq = effects::create (s.song->getEdit(), "eq");
    CHECK_FALSE (sidechain::hasKey (*eq));

    const auto sources = sidechain::keySources (*s.compressor);
    CHECK (sources.contains (s.kick));
    CHECK_FALSE (sources.contains (s.bass));
    CHECK_FALSE (sources.contains (s.bus)); // the bass sends to it: its own sound would key it
    CHECK_FALSE (sidechain::setKey (*s.compressor, s.bus));
    CHECK (sidechain::keyOf (*s.compressor) == nullptr);
}

TEST_CASE ("sidechain: a keyed Compressor ducks the bass while the key plays; undo takes the key away")
{
    KeySong s;
    auto& um = s.song->getEdit().getUndoManager();

    // Without a key the Compressor listens to the bass itself: the bass is as loud in both halves.
    const auto plain = s.render();
    const auto plainFirst = levelAt (plain, 110.0, 0.3, 0.9), plainSecond = levelAt (plain, 110.0, 1.3, 1.9);
    CHECK (juce::Decibels::gainToDecibels (plainSecond / plainFirst) == doctest::Approx (0.0).epsilon (0.1));

    um.beginNewTransaction ("Key");
    REQUIRE (sidechain::setKey (*s.compressor, s.kick));
    CHECK (sidechain::keyOf (*s.compressor) == s.kick);

    // Keyed: in the first half the key is silent (no reduction at all, so louder than with the bass
    // compressing itself); in the second the kick plays and the bass goes down.
    const auto keyed = s.render();
    const auto first = levelAt (keyed, 110.0, 0.3, 0.9), second = levelAt (keyed, 110.0, 1.3, 1.9);
    MESSAGE ("bass at 110 Hz: plain " << juce::Decibels::gainToDecibels (plainFirst) << " / " << juce::Decibels::gainToDecibels (plainSecond)
             << " dB; keyed " << juce::Decibels::gainToDecibels (first) << " / " << juce::Decibels::gainToDecibels (second) << " dB");
    CHECK (juce::Decibels::gainToDecibels (second / first) < -6.0);

    um.undo();
    CHECK (sidechain::keyOf (*s.compressor) == nullptr);
    um.redo();
    CHECK (sidechain::keyOf (*s.compressor) == s.kick);
    REQUIRE (sidechain::setKey (*s.compressor, nullptr));
    CHECK (sidechain::keyOf (*s.compressor) == nullptr);
}

TEST_CASE ("sidechain: a big song's key sources are worked out quickly, with the same answers")
{
    // Every Compressor lists the tracks that can key it in every refresh of the window. Asked
    // track by track, each question searched the whole song again: a 200-track song took seconds
    // per refresh (mixing step 9's figures). One search from the effect's track answers all.
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::Array<te::AudioTrack*> buses;
    for (int b = 0; b < 4; ++b)
    {
        auto* bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
        sends::makeBus (*bus, sends::nextFreeBus (edit));
        buses.add (bus);
    }

    juce::Array<te::Plugin*> compressors;
    for (int t = 0; t < 120; ++t)
    {
        auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
        sends::addSend (*track, sends::busNumberOf (*buses[t % 4]), -6.0f);
        auto compressor = effects::create (edit, "compressor");
        instruments::appendUserPlugin (*track, compressor);
        compressors.add (compressor.get());
    }

    // A few keys, so the search has more than sends to follow: track 0 keys track 1's compressor.
    REQUIRE (sidechain::setKey (*compressors[1], dynamic_cast<te::AudioTrack*> (compressors[0]->getOwnerTrack())));

    const auto started = juce::Time::getMillisecondCounterHiRes();
    std::vector<juce::Array<te::AudioTrack*>> all;
    for (auto* c : compressors)
        all.push_back (sidechain::keySources (*c));
    const auto ms = juce::Time::getMillisecondCounterHiRes() - started;
    INFO ("key sources of 120 Compressors took " << ms << " ms");
    CHECK (ms < 3000.0); // track by track it took far longer, even here (debug builds included)

    // The same answers as asking track by track.
    for (int i : { 0, 1, 2, 57, 119 })
    {
        auto* owner = dynamic_cast<te::AudioTrack*> (compressors[i]->getOwnerTrack());
        for (auto* track : te::getAudioTracks (edit))
            CHECK (all[(size_t) i].contains (track) == (track != owner && ! sidechain::reaches (*owner, *track, compressors[i])));
    }

    CHECK_FALSE (all[1].contains (buses[1]));   // its own sound reaches that bus
    CHECK (all[1].contains (buses[2]));
    CHECK_FALSE (all[0].contains (dynamic_cast<te::AudioTrack*> (compressors[1]->getOwnerTrack()))); // track 0 already keys it
}

TEST_CASE ("sidechain: the key is saved as a track and comes back on reopening")
{
    KeySong s;
    REQUIRE (sidechain::setKey (*s.compressor, s.kick));

    const auto json = format::write (s.song->getEdit(), s.temp.dir);
    auto copy = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, copy->getEdit(), s.temp.dir, warnings).wasOk());
    CHECK (warnings.isEmpty());

    te::AudioTrack* bass = nullptr;
    te::AudioTrack* kick = nullptr;
    for (auto* t : te::getAudioTracks (copy->getEdit()))
    {
        if (t->getName() == "Bass") bass = t;
        if (t->getName() == "Kick") kick = t;
    }
    REQUIRE (bass != nullptr);
    REQUIRE (kick != nullptr);

    te::Plugin* compressor = nullptr;
    for (auto* p : instruments::userPlugins (*bass))
        if (sidechain::hasKey (*p))
            compressor = p;
    REQUIRE (compressor != nullptr);
    CHECK (sidechain::keyOf (*compressor) == kick);
}

TEST_CASE ("sidechain: deleting the key track takes the key away in the same undo step")
{
    KeySong s;
    auto& edit = s.song->getEdit();
    auto& um = edit.getUndoManager();
    REQUIRE (sidechain::setKey (*s.compressor, s.kick));
    um.beginNewTransaction ("Delete Track");
    sidechain::forgetSource (*s.kick);
    edit.deleteTrack (s.kick);
    CHECK_FALSE (s.compressor->getSidechainSourceID().isValid());
    CHECK_FALSE ((bool) s.compressor->state[te::IDs::sidechainTrigger]); // listens to the bass again

    um.undo();
    auto* kick = te::getAudioTracks (edit)[1];
    REQUIRE (kick->getName() == "Kick");
    CHECK (sidechain::keyOf (*s.compressor) == kick);
}

TEST_CASE ("sidechain: loops through keys are refused, and so is a send that would close one")
{
    KeySong s;
    auto& edit = s.song->getEdit();
    // The kick gets a Compressor too.
    auto kickCompressor = effects::create (edit, "compressor");
    instruments::appendUserPlugin (*s.kick, kickCompressor);

    REQUIRE (sidechain::setKey (*s.compressor, s.kick));       // the kick drives the bass
    CHECK_FALSE (sidechain::keySources (*kickCompressor).contains (s.bass));
    CHECK_FALSE (sidechain::setKey (*kickCompressor, s.bass)); // and the bass can't drive the kick back
    CHECK (sidechain::keySources (*s.compressor).contains (s.kick)); // its own key stays offered

    // The kick's sound reaches the bus through the bass (key, then send): the bus can't key
    // the kick either.
    CHECK (sidechain::reaches (*s.kick, *s.bus));
    CHECK_FALSE (sidechain::setKey (*kickCompressor, s.bus));

    // What send.add checks: a send from a track to a bus loops when the bus's sound already
    // reaches the track. The kick sending to the bus is fine; nothing of the bus reaches it.
    CHECK_FALSE (sidechain::reaches (*s.bus, *s.kick));
    // Once the bass's Compressor has no key, the bass may key the kick (the other way round).
    REQUIRE (sidechain::setKey (*s.compressor, nullptr));
    CHECK (sidechain::setKey (*kickCompressor, s.bass));
    CHECK (sidechain::reaches (*s.bass, *s.kick));
}

TEST_CASE ("sidechain: a track template leaves its keys behind")
{
    KeySong s;
    REQUIRE (sidechain::setKey (*s.compressor, s.kick));
    templates::deleteTrack ("Keyed Bass");
    REQUIRE (templates::saveTrack (*s.bass, "Keyed Bass", true).wasOk());

    auto other = Project::createUntitled (engine());
    juce::String error;
    auto* added = templates::addTrack (other->getEdit(), "Keyed Bass", error);
    REQUIRE_MESSAGE (added != nullptr, error);
    for (auto* p : instruments::userPlugins (*added))
    {
        CHECK_FALSE (p->getSidechainSourceID().isValid());
        CHECK_FALSE ((bool) p->state[te::IDs::sidechainTrigger]);
    }
    templates::deleteTrack ("Keyed Bass");
}

TEST_CASE ("sidechain: a keyed effect moved onto its key track loses the key (it would key itself)")
{
    KeySong s;
    REQUIRE (sidechain::setKey (*s.compressor, s.kick));
    s.song->getEdit().getUndoManager().beginNewTransaction ("Move Compressor");
    REQUIRE (instruments::placeUserPlugin (*s.compressor, *s.kick, 0, false) != nullptr);
    CHECK (sidechain::keyOf (*s.compressor) == nullptr);

    // Moved elsewhere (not its key track), it keeps the key.
    s.song->getEdit().getUndoManager().undo();
    REQUIRE (sidechain::keyOf (*s.compressor) == s.kick);
    auto* other = s.song->getEdit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (s.song->getEdit()), nullptr).get();
    REQUIRE (instruments::placeUserPlugin (*s.compressor, *other, 0, false) != nullptr);
    CHECK (sidechain::keyOf (*s.compressor) == s.kick);
}

TEST_CASE ("sidechain: a keyed Gate opens with the key's sound, not its own track's; saved and reopened")
{
    KeySong s;
    auto& edit = s.song->getEdit();
    auto& um = edit.getUndoManager();
    s.compressor->setEnabled (false); // the gate alone

    auto gate = effects::create (edit, "gate");
    REQUIRE (gate != nullptr);
    instruments::appendUserPlugin (*s.bass, gate);
    CHECK (sidechain::hasKey (*gate));
    CHECK (sidechain::keySources (*gate).contains (s.kick));

    // Without a key the bass (-6 dB) holds its own gate (-40 dB) open all the way.
    const auto plain = s.render();
    const auto plainFirst = levelAt (plain, 110.0, 0.3, 0.9), plainSecond = levelAt (plain, 110.0, 1.3, 1.9);
    CHECK (juce::Decibels::gainToDecibels (plainSecond / plainFirst) == doctest::Approx (0.0).epsilon (0.1));

    um.beginNewTransaction ("Key");
    REQUIRE (sidechain::setKey (*gate, s.kick));
    CHECK ((bool) gate->state[te::IDs::sidechainTrigger]);

    // Keyed to the kick (the second second only): shut while the kick is silent, open with it.
    const auto keyed = s.render();
    const auto first = levelAt (keyed, 110.0, 0.3, 0.9), second = levelAt (keyed, 110.0, 1.3, 1.9);
    MESSAGE ("bass at 110 Hz through the gate: plain " << juce::Decibels::gainToDecibels (plainFirst) << " / " << juce::Decibels::gainToDecibels (plainSecond)
             << " dB; keyed " << juce::Decibels::gainToDecibels (first) << " / " << juce::Decibels::gainToDecibels (second) << " dB");
    CHECK (juce::Decibels::gainToDecibels (first / plainFirst) < -60.0);                                     // shut
    CHECK (juce::Decibels::gainToDecibels (second / plainSecond) == doctest::Approx (0.0).epsilon (0.1)); // open, as it was

    um.undo();
    CHECK (sidechain::keyOf (*gate) == nullptr);
    CHECK_FALSE ((bool) gate->state[te::IDs::sidechainTrigger]);
    um.redo();
    REQUIRE (sidechain::keyOf (*gate) == s.kick);

    // Saved and reopened: the key comes back, and the gate listens to it.
    const auto json = format::write (edit, s.temp.dir);
    auto copy = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, copy->getEdit(), s.temp.dir, warnings).wasOk());
    CHECK (warnings.isEmpty());

    te::AudioTrack* bass = nullptr;
    te::AudioTrack* kick = nullptr;
    for (auto* t : te::getAudioTracks (copy->getEdit()))
    {
        if (t->getName() == "Bass") bass = t;
        if (t->getName() == "Kick") kick = t;
    }
    REQUIRE (bass != nullptr);
    REQUIRE (kick != nullptr);

    te::Plugin* reopened = nullptr;
    for (auto* p : instruments::userPlugins (*bass))
        if (p->getPluginType() == gate->getPluginType())
            reopened = p;
    REQUIRE (reopened != nullptr);
    CHECK (sidechain::keyOf (*reopened) == kick);
    CHECK ((bool) reopened->state[te::IDs::sidechainTrigger]);
}
