#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/Effects.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Sends.h"

#include <tracktion_engine/testing/tracktion_EnginePlayer.h>

using namespace label;
using namespace label::test;

namespace
{
    const auto unity = te::decibelsToVolumeFaderPosition (0.0f);

    juce::var flat (std::initializer_list<double> values)
    {
        juce::Array<juce::var> a;
        for (auto v : values)
            a.add (v);
        return a;
    }

    /** A song with one track playing a 2 s sine at 0.25. */
    struct ToneSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::AudioTrack* track = nullptr;

        ToneSong()
        {
            juce::StringArray errors;
            REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Sine.wav"), 2.0, 220.0, 0.25f) }, nullptr, {}, errors).size() == 1);
            track = te::getAudioTracks (song->getEdit())[0];
        }

        te::AutomatableParameter& volume()  { return *track->getVolumePlugin()->volParam; }

        juce::AudioBuffer<float> render()
        {
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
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
            return readAudio (out);
        }
    };

    float peakBetween (const juce::AudioBuffer<float>& audio, double from, double to, double rate = 48000.0)
    {
        const auto start = (int) (from * rate);
        const auto end = std::min (audio.getNumSamples(), (int) (to * rate));
        return audio.getMagnitude (0, start, end - start);
    }
}

TEST_CASE ("a track's volume, pan, sends and built-in effect parameters can be automated, by key")
{
    ToneSong s;
    auto& edit = s.song->getEdit();
    auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*bus, 0);
    auto* send = sends::addSend (*s.track, 0, -6.0f);
    REQUIRE (send != nullptr);
    auto eq = effects::create (edit, "eq");
    REQUIRE (eq != nullptr);
    instruments::appendUserPlugin (*s.track, eq);

    const auto params = automation::parametersOf (*s.track);
    REQUIRE (params.size() == 3 + eq->getAutomatableParameters().size());
    CHECK (params[0] == &s.volume());
    CHECK (params[1] == s.track->getVolumePlugin()->panParam.get());
    CHECK (params[2] == send->gain.get());

    for (auto* p : params)
        CHECK (automation::find (edit, automation::keyOf (*p)) == p);

    CHECK (automation::find (edit, "") == nullptr);
    CHECK (automation::find (edit, "nonsense") == nullptr);
    CHECK (automation::find (edit, automation::keyOf (s.volume()) + "x") == nullptr);

    // Lanes name what they control.
    automation::setShown (*s.track, automation::keyOf (*send->gain), true);
    const auto described = automation::describe (*s.track);
    CHECK (described["mode"] == "read");
    REQUIRE (described["lanes"].size() == 1);
    CHECK (described["lanes"][0]["name"].toString() == "Send to " + bus->getName());
    CHECK (described["lanes"][0]["kind"] == "volume");
    CHECK ((bool) described["lanes"][0]["shown"]);

    // A removed effect's parameters are gone (the plugin cache keeps it alive for undo).
    const auto eqKey = automation::keyOf (*eq->getAutomatableParameters()[0]);
    eq->deleteFromParent();
    CHECK (automation::find (edit, eqKey) == nullptr);
}

TEST_CASE ("automation points are sorted, clamped, and malformed ones are refused")
{
    ToneSong s;
    auto& volume = s.volume();

    CHECK (automation::setPoints (volume, flat ({ 1.0, 0.5, 0.0, 0.0, 2.0, 0.25 }), nullptr));
    const auto points = automation::pointsOf (volume);
    REQUIRE (points.size() == 6);
    CHECK ((double) points[0] == 0.0);
    CHECK ((double) points[1] == doctest::Approx (1.0)); // clamped to the fader's top
    CHECK ((double) points[2] == doctest::Approx (0.25));
    CHECK ((double) points[3] == 1.0);
    CHECK ((double) points[4] == doctest::Approx (0.5));

    CHECK_FALSE (automation::setPoints (volume, flat ({ 1.0, 0.5 }), nullptr));
    CHECK_FALSE (automation::setPoints (volume, juce::var ("points"), nullptr));
    CHECK_FALSE (automation::setPoints (volume, flat ({ 1.0, std::numeric_limits<double>::quiet_NaN(), 0.0 }), nullptr));
    CHECK (automation::pointsOf (volume).size() == 6); // unchanged by refused input

    CHECK (automation::setPoints (volume, juce::Array<juce::var>(), nullptr));
    CHECK (volume.getCurve().getNumPoints() == 0);
}

TEST_CASE ("a volume curve shapes what plays, and undo takes it back")
{
    ToneSong s;
    auto& um = s.song->getEdit().getUndoManager();

    const auto steady = s.render();
    CHECK (peakBetween (steady, 0.1, 0.4) == doctest::Approx (0.25f).epsilon (0.05));

    // Silent for the first half second, then up to full volume by 1 s.
    um.beginNewTransaction();
    REQUIRE (automation::setPoints (s.volume(), flat ({ 0.0, 0.0, 0.0, 0.5, 0.0, 0.0, 1.0, unity, 0.0 }), &um));
    const auto faded = s.render();
    CHECK (peakBetween (faded, 0.05, 0.45) < 0.001f);
    CHECK (peakBetween (faded, 0.6, 0.7) > 0.0005f);
    CHECK (peakBetween (faded, 0.6, 0.7) < 0.2f);
    CHECK (peakBetween (faded, 1.2, 1.9) == doctest::Approx (0.25f).epsilon (0.05));

    um.beginNewTransaction();
    REQUIRE (um.undo());
    CHECK (s.volume().getCurve().getNumPoints() == 0);
    const auto restored = s.render();
    CHECK (peakBetween (restored, 0.1, 0.4) == doctest::Approx (0.25f).epsilon (0.05));
}

TEST_CASE ("a send that changes while it plays glides to its new level")
{
    ToneSong s;
    auto& edit = s.song->getEdit();
    auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*bus, 0);
    auto* send = sends::addSend (*s.track, 0, 0.0f);
    REQUIRE (send != nullptr);

    // On and off a dozen times, each within a millisecond: some fall where the wave is high.
    juce::Array<juce::var> points;
    for (int i = 0; i < 12; ++i)
    {
        const auto at = 0.3 + i * 0.1137;
        const auto before = i % 2 == 0 ? unity : 0.0f, after = i % 2 == 0 ? 0.0f : unity;
        for (auto v : { at, (double) before, 0.0, at + 0.001, (double) after, 0.0 })
            points.add (v);
    }
    REQUIRE (automation::setPoints (*send->gain, points, nullptr));

    const auto audio = s.render();
    CHECK (peakBetween (audio, 0.1, 0.25) == doctest::Approx (0.5f).epsilon (0.05)); // with the send
    CHECK (peakBetween (audio, 0.33, 0.39) == doctest::Approx (0.25f).epsilon (0.05)); // without

    float step = 0;
    const auto* samples = audio.getReadPointer (0);
    for (int i = (int) (0.1 * 48000); i < (int) (1.9 * 48000); ++i)
        step = std::max (step, std::abs (samples[i] - samples[i - 1]));

    // The wave itself moves 0.0145 at most from one sample to the next; a jump of the send, up to 0.25.
    MESSAGE ("largest step " << step);
    CHECK (step < 0.025f);
}

TEST_CASE ("automation, lanes and modes are saved and reopened")
{
    ToneSong s;
    auto& edit = s.song->getEdit();
    auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*bus, 2);
    auto* send = sends::addSend (*s.track, 2, -12.0f);
    auto reverb = effects::create (edit, "reverb");
    instruments::appendUserPlugin (*s.track, reverb);
    auto* reverbParam = reverb->getAutomatableParameters()[0];

    s.track->getVolumePlugin()->setVolumeDb (-6.0f);
    REQUIRE (automation::setPoints (s.volume(), flat ({ 0.0, 0.2, 0.0, 1.0, 0.8, 0.5 }), nullptr));
    REQUIRE (automation::setPoints (*send->gain, flat ({ 0.5, 0.3, -0.25 }), nullptr));
    REQUIRE (automation::setPoints (*reverbParam, flat ({ 0.0, reverbParam->getValueRange().getStart(), 0.0, 1.5, reverbParam->getValueRange().getEnd(), 0.0 }), nullptr));
    automation::setShown (*s.track, automation::keyOf (*s.track->getVolumePlugin()->panParam), true);
    automation::setShown (*s.track, automation::keyOf (s.volume()), true);
    automation::setMode (*s.track, te::AutomationMode::touch);

    // Wherever playback left the automated values, the song saves what the user set.
    s.volume().updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.0));
    reverbParam->updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.5));
    CHECK (s.volume().getCurrentValue() == doctest::Approx (0.8f));
    const auto json = format::write (edit, s.temp.dir);
    CHECK ((double) json["tracks"][0]["volumeDb"] == doctest::Approx (-6.0));
    CHECK ((double) json["tracks"][0]["sends"][0]["levelDb"] == doctest::Approx (-12.0));

    s.volume().updateToFollowCurve (tracktion::TimePosition::fromSeconds (0.0));
    reverbParam->updateToFollowCurve (tracktion::TimePosition::fromSeconds (0.0));
    CHECK (juce::JSON::toString (format::write (edit, s.temp.dir)) == juce::JSON::toString (json));

    // Curves are saved once, in "automation", not again inside the plugin's own state.
    const auto& automationJson = json["tracks"][0]["automation"];
    CHECK (automationJson["mode"] == "touch");
    REQUIRE (automationJson["lanes"].size() == 4);
    CHECK (automationJson["lanes"][0]["target"] == "pan");
    CHECK ((bool) automationJson["lanes"][0]["shown"]);
    CHECK (automationJson["lanes"][0]["points"].size() == 0);
    CHECK (automationJson["lanes"][1]["target"] == "volume");
    CHECK (automationJson["lanes"][2]["target"] == "send");
    CHECK ((int) automationJson["lanes"][2]["bus"] == 2);
    CHECK (automationJson["lanes"][3]["target"] == "plugin");
    CHECK ((int) automationJson["lanes"][3]["plugin"] == 0);
    CHECK_FALSE (json["tracks"][0]["plugins"][0]["state"].toString().contains ("AUTOMATIONCURVE"));

    // Reopen into a fresh song.
    auto copy = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, copy->getEdit(), s.temp.dir, warnings).wasOk());
    auto* track = te::getAudioTracks (copy->getEdit())[0];
    CHECK ((automation::modeOf (*track) == te::AutomationMode::touch));
    CHECK (juce::JSON::toString (automation::pointsOf (*track->getVolumePlugin()->volParam))
           == juce::JSON::toString (automation::pointsOf (s.volume())));
    CHECK (automation::userValueOf (*track->getVolumePlugin()->volParam) == doctest::Approx (te::decibelsToVolumeFaderPosition (-6.0f)));
    CHECK (sends::sendsOf (*track)[0]->gain->getCurve().getNumPoints() == 1);
    CHECK (instruments::userPlugins (*track)[0]->getAutomatableParameters()[0]->getCurve().getNumPoints() == 2);

    const auto shown = automation::shownLanes (*track);
    REQUIRE (shown.size() == 2);
    CHECK (shown[0] == automation::keyOf (*track->getVolumePlugin()->panParam));
    CHECK (shown[1] == automation::keyOf (*track->getVolumePlugin()->volParam));

    // And it saves back the same automation (plugin ids are new in every opened song).
    const auto again = format::write (copy->getEdit(), s.temp.dir);
    CHECK (juce::JSON::toString (again["tracks"][0]["automation"]) == juce::JSON::toString (automationJson));
    CHECK ((double) again["tracks"][0]["volumeDb"] == doctest::Approx (-6.0));
}

TEST_CASE ("playback following a curve never changes what a song saves, for every built-in effect and instrument")
{
    ToneSong s;
    auto& edit = s.song->getEdit();
    auto midi = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::appendUserPlugin (*midi, instruments::create (edit, instruments::presets()[0].id));

    for (const auto& type : effects::list())
        if (auto plugin = effects::create (edit, type.id))
            instruments::appendUserPlugin (*s.track, plugin);

    const auto settle = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (20); };
    int automated = 0, mapped = 0;

    for (auto* track : { s.track, midi.get() })
    {
        for (auto* plugin : instruments::userPlugins (*track))
        {
            for (auto* param : plugin->getAutomatableParameters())
            {
                INFO (plugin->getName() << " / " << param->paramID);
                const auto range = param->getValueRange();

                // The user sets a value; then a curve sweeps the whole range.
                param->setParameter (range.getStart() + range.getLength() * 0.3f, juce::sendNotificationSync);
                REQUIRE (automation::setPoints (*param, flat ({ 0.0, range.getStart(), 0.0, 1.0, range.getEnd(), 0.0 }), nullptr));
                param->updateToFollowCurve (tracktion::TimePosition());
                settle();
                const auto before = juce::JSON::toString (format::write (edit, s.temp.dir));

                param->updateToFollowCurve (tracktion::TimePosition::fromSeconds (0.6));
                settle();
                CHECK (param->getCurrentValue() != doctest::Approx (range.getStart()));
                CHECK (juce::JSON::toString (format::write (edit, s.temp.dir)) == before);

                // And playback changes don't count as edits.
                if (const auto property = automation::propertyOf (*param))
                {
                    ++mapped;
                    CHECK (automation::isPlaybackChange (edit, plugin->state, *property));
                }

                REQUIRE (automation::setPoints (*param, juce::Array<juce::var>(), nullptr));
                ++automated;
            }
        }
    }

    CHECK (automated > 20);
    CHECK (mapped == automated);
}

TEST_CASE ("songs without automation save no automation field")
{
    ToneSong s;
    const auto json = format::write (s.song->getEdit(), s.temp.dir);
    CHECK_FALSE (json["tracks"][0].hasProperty ("automation"));
}

TEST_CASE ("moving a control while playing in touch mode writes it into the curve")
{
    te::test_utilities::EnginePlayer player (engine(), { .sampleRate = 44100.0, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                         .inputNames = {}, .outputNames = {} });
    ToneSong s;
    auto& edit = s.song->getEdit();
    auto& transport = edit.getTransport();
    edit.getAutomationRecordManager().setReadingAutomation (true);
    edit.getAutomationRecordManager().setWritingAutomation (true);
    transport.ensureContextAllocated();
    edit.dispatchPendingUpdatesSynchronously();

    auto& volume = s.volume();
    const auto pump = [&] (double seconds)
    {
        for (int i = 0; i < (int) (seconds * 10); ++i)
        {
            player.process (4410);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        }
    };

    // Read mode: playing doesn't write.
    transport.play (false);
    pump (0.3);
    volume.parameterChangeGestureBegin();
    volume.setParameter (0.2f, juce::sendNotificationSync);
    volume.parameterChangeGestureEnd();
    pump (0.2);
    transport.stop (false, false);
    REQUIRE (waitFor ([&] { return ! transport.isPlaying(); }));
    CHECK (volume.getCurve().getNumPoints() == 0);

    // Touch: from where the control is grabbed until it is let go.
    automation::setMode (*s.track, te::AutomationMode::touch);
    transport.setPosition (tracktion::TimePosition());
    transport.play (false);
    pump (0.3);
    volume.parameterChangeGestureBegin();
    for (int i = 0; i < 5; ++i)
    {
        volume.setParameter (0.1f + 0.1f * (float) i, juce::sendNotificationSync);
        pump (0.1);
    }
    volume.parameterChangeGestureEnd();
    pump (0.3);
    transport.stop (false, false);
    REQUIRE (waitFor ([&] { return ! edit.getAutomationRecordManager().isRecordingAutomation(); }));

    auto& curve = volume.getCurve();
    REQUIRE (curve.getNumPoints() >= 2);
    CHECK (curve.getPointTime (0).inSeconds() == doctest::Approx (0.3).epsilon (0.2));
    CHECK (curve.getValueAt (tracktion::TimePosition::fromSeconds (0.75), 0.0f) == doctest::Approx (0.5f).epsilon (0.15));
    CHECK ((automation::modeOf (*s.track) == te::AutomationMode::touch));
}

TEST_CASE ("latch keeps writing after the control is let go, write replaces the pass, and a touch pass replaces only what it touched")
{
    te::test_utilities::EnginePlayer player (engine(), { .sampleRate = 44100.0, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                         .inputNames = {}, .outputNames = {} });
    ToneSong s;
    auto& edit = s.song->getEdit();
    auto& transport = edit.getTransport();
    edit.getAutomationRecordManager().setReadingAutomation (true);
    edit.getAutomationRecordManager().setWritingAutomation (true);
    transport.ensureContextAllocated();
    edit.dispatchPendingUpdatesSynchronously();
    automation::PassKeeper keeper (edit); // as Session has one
    keeper.watch();

    auto& volume = s.volume();
    const auto pump = [&] (double seconds)
    {
        for (int i = 0; i < (int) (seconds * 10); ++i)
        {
            player.process (4410);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        }
    };
    const auto at = [&] (double seconds) { return volume.getCurve().getValueAt (tracktion::TimePosition::fromSeconds (seconds), -1.0f); };

    // Hears the transport's change notices. All of a broadcaster's listeners are called in one go,
    // so once this has heard one, Tracktion's automation recorder has too.
    struct Heard : juce::ChangeListener
    {
        bool heard = false;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { heard = true; }
    } started;
    transport.addChangeListener (&started);
    const juce::ScopeGuard stopListening ([&] { transport.removeChangeListener (&started); });

    // One pass from the start: grab the control at 0.3 s, move it, let go at 0.8 s, stop at 1.4 s.
    // `prepare` sets up the curve and the mode, again before each new attempt.
    const auto pass = [&] (float value, std::function<void()> prepare)
    {
        // Grab only once playback is really under way. The playback context's position is the
        // playhead's own (the transport's lags behind it). On CI the first play after the song is
        // made can take seconds to start, or sometimes never starts (seen on Windows, Linux and
        // macOS runners, never on a desktop): like a user, press play again if nothing moves.
        // A write pass is never restarted: one stopped early has already been written and has
        // switched the track to latch (a second attempt then wrote from the wrong place), and
        // Tracktion asserts when a write pass stops with nothing recorded.
        const auto playhead = [&]
        {
            auto* context = transport.getCurrentPlaybackContext();
            return context != nullptr ? context->getPosition().inSeconds() : 0.0;
        };

        const auto underWay = [&] { return playhead() >= 0.29 && playhead() < 1.0; };

        const auto writing = [&] { return automation::modeOf (*s.track) == te::AutomationMode::write; };
        prepare();
        const bool canRetry = ! writing();

        for (int attempt = 0; attempt < 3 && (attempt == 0 || ! underWay()); ++attempt)
        {
            if (attempt > 0)
            {
                REQUIRE_MESSAGE (canRetry, "playback didn't start within 10 s; a write pass can't be restarted");
                MESSAGE ("playback didn't start; playing again (attempt " << attempt + 1 << ")");
                transport.stop (false, false);
                waitFor ([&] { return ! transport.isPlaying(); });
                prepare(); // the stopped attempt may have recorded
            }

            transport.setPosition (tracktion::TimePosition());
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20); // older transport notices first
            started.heard = false;
            transport.play (false);

            // Tracktion punches a write pass in from an async "transport changed" notice, at the
            // transport position it reads then. Let that notice arrive before any audio plays:
            // on a slow runner the playhead had moved ~0.29 s first and the pass started there.
            for (const auto giveUp = juce::Time::getMillisecondCounter() + 5000;
                 ! started.heard && juce::Time::getMillisecondCounter() < giveUp;)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

            // Bounded by the clock, not by blocks: until the graph is ready, blocks cost nothing.
            // The first play after the song is made can take seconds on a slow CI machine.
            for (const auto giveUp = juce::Time::getMillisecondCounter() + (attempt == 0 ? 10000 : 5000);
                 ! underWay() && juce::Time::getMillisecondCounter() < giveUp;)
            {
                player.process (441);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            }
        }

        REQUIRE (playhead() == doctest::Approx (0.3).epsilon (0.1));
        volume.parameterChangeGestureBegin();
        for (int i = 0; i < 5; ++i)
        {
            volume.setParameter (value, juce::sendNotificationSync);
            pump (0.1);
        }
        volume.parameterChangeGestureEnd();
        pump (0.6);
        transport.stop (false, false);
        REQUIRE (waitFor ([&] { return ! transport.isPlaying() && ! edit.getAutomationRecordManager().isRecordingAutomation(); }));
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100); // the keeper restores a moment after
    };

    // An earlier pass: a flat line at 0.9 over the whole tone.
    const auto earlier = [&] { REQUIRE (automation::setPoints (volume, flat ({ 0.0, 0.9, 0.0, 2.0, 0.9, 0.0 }), nullptr)); };

    SUBCASE ("touch: the curve goes back to the earlier pass once the control is let go")
    {
        pass (0.3f, [&] { earlier(); automation::setMode (*s.track, te::AutomationMode::touch); });
        CHECK (at (0.1) == doctest::Approx (0.9f).epsilon (0.02));
        CHECK (at (0.6) == doctest::Approx (0.3f).epsilon (0.1));
        CHECK (at (1.3) == doctest::Approx (0.9f).epsilon (0.02));
        CHECK (at (1.9) == doctest::Approx (0.9f).epsilon (0.02));
        CHECK ((automation::modeOf (*s.track) == te::AutomationMode::touch));
    }

    SUBCASE ("latch: the last value holds until playback stops; the earlier pass is kept after that")
    {
        pass (0.3f, [&] { earlier(); automation::setMode (*s.track, te::AutomationMode::latch); });
        CHECK (at (0.1) == doctest::Approx (0.9f).epsilon (0.02));
        CHECK (at (0.6) == doctest::Approx (0.3f).epsilon (0.1));
        CHECK (at (1.2) == doctest::Approx (0.3f).epsilon (0.1)); // let go at 0.8 s, still the held value
        CHECK (at (1.9) == doctest::Approx (0.9f).epsilon (0.02)); // after the stop: untouched
        CHECK ((automation::modeOf (*s.track) == te::AutomationMode::latch));
    }

    SUBCASE ("write: the whole pass is written from where playback started, then the track is in latch")
    {
        pass (0.3f, [&]
        {
            earlier();
            volume.setParameter (0.5f, juce::sendNotificationSync);
            automation::setMode (*s.track, te::AutomationMode::write);
        });
        // Written before the control was touched (at 0.3 s). Not looked at any earlier: on a busy
        // computer the first tenth of a second can pass before the recording starts.
        CHECK (at (0.22) == doctest::Approx (0.5f).epsilon (0.1));
        CHECK (at (0.6) == doctest::Approx (0.3f).epsilon (0.1));
        CHECK (at (1.9) == doctest::Approx (0.9f).epsilon (0.02)); // after the stop: untouched
        // Tracktion's rule (as in most DAWs): after a write pass the track latches, so the next
        // pass doesn't wipe the whole song again.
        CHECK ((automation::modeOf (*s.track) == te::AutomationMode::latch));
    }

    SUBCASE ("each pass is one undo step")
    {
        auto& um = edit.getUndoManager();
        pass (0.3f, [&]
        {
            earlier();
            um.beginNewTransaction();
            automation::setMode (*s.track, te::AutomationMode::latch);
        });
        um.beginNewTransaction();
        REQUIRE (um.undo());
        CHECK (volume.getCurve().getNumPoints() == 2); // the pass and the point after it, together
        CHECK (at (0.6) == doctest::Approx (0.9f).epsilon (0.02));
        CHECK (at (1.2) == doctest::Approx (0.9f).epsilon (0.02));
    }
}

TEST_CASE ("bent curves play the values the lane draws (the same samples as tests/ui/automation.test.ts)")
{
    ToneSong s;
    auto& volume = s.volume();

    struct Case { double curve, from, to; std::array<double, 5> expected; };
    const Case cases[] {
        { 0.0,  0.2, 0.9, { 0.2, 0.34, 0.55, 0.795, 0.9 } },
        { 0.25, 0.2, 0.9, { 0.2, 0.255794, 0.384752, 0.666732, 0.9 } },
        { 0.25, 0.9, 0.1, { 0.9, 0.836235, 0.688854, 0.366592, 0.1 } },
        { -0.4, 0.2, 0.9, { 0.2, 0.606543, 0.795547, 0.883659, 0.9 } },
        { 0.8,  0.2, 0.9, { 0.2, 0.2, 0.2, 0.242071, 0.9 } },
        { 0.8,  0.9, 0.1, { 0.9, 0.9, 0.9, 0.851918, 0.1 } },
        { -0.9, 0.9, 0.1, { 0.9, 0.1, 0.1, 0.1, 0.1 } },
    };
    const double times[] { 0.4, 0.9, 1.5, 2.2, 3.0 };

    for (const auto& c : cases)
    {
        REQUIRE (automation::setPoints (volume, flat ({ 0.5, c.from, c.curve, 2.5, c.to, 0.0 }), nullptr));

        for (size_t i = 0; i < 5; ++i)
        {
            INFO ("curve " << c.curve << " from " << c.from << " at " << times[i]);
            CHECK (volume.getCurve().getValueAt (tracktion::TimePosition::fromSeconds (times[i]), -1.0f) == doctest::Approx (c.expected[i]).epsilon (0.0001));
        }
    }
}

TEST_CASE ("the master has lanes too: a fade-out plays, saves, and playback leaves the song saved")
{
    ToneSong s;
    auto& edit = s.song->getEdit();
    auto mv = edit.getMasterVolumePlugin();
    REQUIRE (mv != nullptr);
    mv->setVolumeDb (0.0f);
    auto eq = effects::create (edit, "eq");
    edit.getMasterPluginList().insertPlugin (eq, 0, nullptr);

    const auto params = automation::masterParameters (edit);
    REQUIRE (params.size() == 2 + eq->getAutomatableParameters().size());
    CHECK (params[0] == mv->volParam.get());
    CHECK (automation::find (edit, automation::keyOf (*mv->volParam)) == mv->volParam.get());
    CHECK (automation::find (edit, automation::keyOf (*eq->getAutomatableParameters()[0])) == eq->getAutomatableParameters()[0]);
    CHECK (automation::isMasterParameter (edit, *mv->volParam));
    CHECK_FALSE (automation::isMasterParameter (edit, s.volume()));

    // A fade-out over the second half: full until 1 s, silent at 2 s.
    REQUIRE (automation::setPoints (*mv->volParam, flat ({ 1.0, unity, 0.0, 2.0, 0.0, 0.0 }), nullptr));
    automation::setMasterShown (edit, automation::keyOf (*mv->volParam), true);
    const auto faded = s.render();
    CHECK (peakBetween (faded, 0.2, 0.8) == doctest::Approx (0.25f).epsilon (0.06));
    CHECK (peakBetween (faded, 1.9, 1.99) < 0.03f);

    const auto described = automation::describeMaster (edit);
    CHECK (described["mode"] == "read");
    REQUIRE (described["lanes"].size() == 1);
    CHECK ((bool) described["lanes"][0]["shown"]);
    CHECK (described["lanes"][0]["name"] == "Volume");

    // Playback moves the master volume; the song saves the user's 0 dB, so it stays saved.
    mv->volParam->updateToFollowCurve (tracktion::TimePosition());
    const auto json = format::write (edit, s.temp.dir);
    mv->volParam->updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.8));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    CHECK (juce::JSON::toString (format::write (edit, s.temp.dir)) == juce::JSON::toString (json));
    CHECK ((double) json["master"]["volumeDb"] == doctest::Approx (0.0).epsilon (0.001));
    CHECK (automation::isPlaybackChange (edit, mv->state, te::IDs::volume));

    // And it reopens with the curve and the open lane.
    auto copy = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, copy->getEdit(), s.temp.dir, warnings).wasOk());
    auto copyMv = copy->getEdit().getMasterVolumePlugin();
    CHECK (juce::JSON::toString (automation::pointsOf (*copyMv->volParam)) == juce::JSON::toString (automation::pointsOf (*mv->volParam)));
    CHECK (automation::shownMasterLanes (copy->getEdit()).size() == 1);
}
