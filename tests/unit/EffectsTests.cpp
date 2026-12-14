#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/Sends.h"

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

namespace
{
    /** An instrument track (synth, EQ, Reverb, Delay) and an empty audio track, history cleared. */
    struct InsertsSong
    {
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::AudioTrack* keys = nullptr;
        te::AudioTrack* other = nullptr;
        te::Plugin::Ptr synth, eq, reverb, delay;

        InsertsSong()
        {
            auto& edit = song->getEdit();
            keys = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            instruments::setKind (*keys, "instrument");
            synth = instruments::create (edit, instruments::presets()[0].id);
            instruments::appendUserPlugin (*keys, synth);

            const auto add = [&] (te::Plugin::Ptr& plugin, const char* type)
            {
                plugin = effects::create (edit, type);
                REQUIRE (plugin != nullptr);
                instruments::appendUserPlugin (*keys, plugin);
            };
            add (eq, "eq");
            add (reverb, "reverb");
            add (delay, "delay");

            other = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (500); // let Tracktion settle
            edit.getUndoManager().clearUndoHistory();
        }

        juce::StringArray order (te::AudioTrack& track) const
        {
            juce::StringArray names;
            for (auto* p : instruments::userPlugins (track))
                names.add (p == synth.get() ? "synth" : p == eq.get() ? "eq" : p == reverb.get() ? "reverb" : p == delay.get() ? "delay" : p->getName());
            return names;
        }

        /** True if every user plugin comes before the track's own volume/pan. */
        static bool insertsBeforeFader (te::AudioTrack& track)
        {
            const auto fader = track.pluginList.indexOf (track.getVolumePlugin());
            for (auto* p : instruments::userPlugins (track))
                if (track.pluginList.indexOf (p) > fader)
                    return false;
            return true;
        }
    };
}

TEST_CASE ("inserts: an effect moves within its track, after the instrument, in one undo step")
{
    InsertsSong s;
    auto& um = s.song->getEdit().getUndoManager();

    um.beginNewTransaction ("Move Delay");
    CHECK (instruments::placeUserPlugin (*s.delay, *s.keys, 1, false) == s.delay.get()); // the same plugin, not a reload
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,delay,eq,reverb");

    um.beginNewTransaction ("Move EQ");
    instruments::placeUserPlugin (*s.eq, *s.keys, 99, false); // past the end: last
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,delay,reverb,eq");

    um.beginNewTransaction ("Move Reverb");
    instruments::placeUserPlugin (*s.reverb, *s.keys, 0, false); // above the instrument: just after it
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,reverb,delay,eq");
    CHECK (InsertsSong::insertsBeforeFader (*s.keys));

    um.undo();
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,delay,reverb,eq");
    um.undo();
    um.undo();
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,eq,reverb,delay");

    // The instrument is the track's sound: it doesn't move.
    CHECK (instruments::placeUserPlugin (*s.synth, *s.keys, 2, false) == nullptr);
    CHECK (instruments::placeUserPlugin (*s.synth, *s.other, 0, true) == nullptr);
}

TEST_CASE ("inserts: an effect moves to another track with its automation; a copy takes its settings, not its automation")
{
    InsertsSong s;
    auto& edit = s.song->getEdit();
    auto& um = edit.getUndoManager();
    auto* gain = s.eq->getAutomatableParameters()[0];
    gain->getCurve().addPoint (tracktion::TimePosition::fromSeconds (0.0), gain->getValueRange().getStart(), 0.0f, nullptr);
    gain->getCurve().addPoint (tracktion::TimePosition::fromSeconds (1.0), gain->getValueRange().getEnd(), 0.0f, nullptr);
    um.clearUndoHistory();

    um.beginNewTransaction ("Move EQ");
    REQUIRE (instruments::placeUserPlugin (*s.eq, *s.other, 0, false) == s.eq.get());
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,reverb,delay");
    CHECK (s.order (*s.other).joinIntoString (",") == "eq");
    CHECK (s.eq->getOwnerTrack() == s.other);
    CHECK (gain->getCurve().getNumPoints() == 2);
    CHECK (InsertsSong::insertsBeforeFader (*s.other));

    um.undo();
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,eq,reverb,delay");
    CHECK (instruments::userPlugins (*s.other).isEmpty());

    // A copy: new ids, the same settings, no curves; the original stays where it is.
    s.reverb->getAutomatableParameters()[0]->setParameter (0.25f, juce::sendNotificationSync);
    um.beginNewTransaction ("Copy EQ");
    auto* copy = instruments::placeUserPlugin (*s.eq, *s.other, 0, true);
    REQUIRE (copy != nullptr);
    CHECK (copy != s.eq.get());
    CHECK (copy->itemID != s.eq->itemID);
    CHECK (copy->getPluginType() == s.eq->getPluginType());
    CHECK (copy->getAutomatableParameters()[0]->getCurve().getNumPoints() == 0);
    CHECK (gain->getCurve().getNumPoints() == 2);
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,eq,reverb,delay");

    um.beginNewTransaction ("Copy Reverb");
    auto* reverbCopy = instruments::placeUserPlugin (*s.reverb, *s.keys, 1, true); // a copy on its own track
    REQUIRE (reverbCopy != nullptr);
    CHECK (reverbCopy->getAutomatableParameters()[0]->getCurrentValue() == doctest::Approx (0.25f));
    CHECK (instruments::userPlugins (*s.keys).size() == 5);
    CHECK (instruments::userPlugins (*s.keys)[1] == reverbCopy);

    um.undo();
    um.undo();
    CHECK (instruments::userPlugins (*s.other).isEmpty());
    CHECK (instruments::userPlugins (*s.keys).size() == 4);
}

TEST_CASE ("inserts: on a bus and a track with an input stage and a pre-fader send, effects stay between them")
{
    InsertsSong s;
    auto& edit = s.song->getEdit();
    auto& um = edit.getUndoManager();

    // A bus (its return first) with a Reverb; the instrument track gets an input stage and a
    // pre-fader send to it.
    auto* bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
    sends::makeBus (*bus, sends::nextFreeBus (edit));
    auto busReverb = effects::create (edit, "reverb");
    instruments::appendUserPlugin (*bus, busReverb);
    REQUIRE (channel::ensureInput (*s.keys) != nullptr);
    auto* send = sends::addSend (*s.keys, sends::busNumberOf (*bus), 0.0f);
    REQUIRE (send != nullptr);
    channel::setPreFader (*send, true, nullptr);
    um.clearUndoHistory();

    const auto inOrder = [] (te::AudioTrack& track)
    {
        // input stage < every user effect < every send < volume/pan
        const auto at = [&] (te::Plugin* p) { return track.pluginList.indexOf (p); };
        const auto input = channel::inputOf (track) != nullptr ? at (channel::inputOf (track)) : -1;
        const auto fader = at (track.getVolumePlugin());
        for (auto* p : instruments::userPlugins (track))
        {
            if (! p->isSynth() && at (p) < input) return false;
            for (auto* send : sends::sendsOf (track))
                if (channel::isPreFader (*send) && at (p) > at (send)) return false;
            if (at (p) > fader) return false;
        }
        return true;
    };

    um.beginNewTransaction();
    REQUIRE (instruments::placeUserPlugin (*s.eq, *s.keys, 99, false) != nullptr); // to the end: still before the send
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,reverb,delay,eq");
    CHECK (inOrder (*s.keys));

    um.beginNewTransaction();
    REQUIRE (instruments::placeUserPlugin (*s.delay, *bus, 0, false) != nullptr); // onto the bus, before its Reverb
    CHECK (instruments::userPlugins (*bus).getFirst() == s.delay.get());
    CHECK (instruments::userPlugins (*bus)[1] == busReverb.get());
    CHECK (bus->pluginList.indexOf (s.delay.get()) > 0); // after the bus's return
    CHECK (inOrder (*bus));

    um.beginNewTransaction();
    REQUIRE (instruments::placeUserPlugin (*busReverb, *s.keys, 1, true) != nullptr); // a copy onto the track
    CHECK (inOrder (*s.keys));
}

TEST_CASE ("inserts: only a track's effects move (not its sends, fader, input stage, nor the master's effects)")
{
    InsertsSong s;
    auto& edit = s.song->getEdit();
    auto* bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
    sends::makeBus (*bus, sends::nextFreeBus (edit));
    auto* send = sends::addSend (*s.keys, sends::busNumberOf (*bus), 0.0f);
    auto* input = channel::ensureInput (*s.keys);
    auto master = effects::create (edit, "limiter");
    edit.getMasterPluginList().insertPlugin (master, 0, nullptr);

    CHECK (instruments::isMovableEffect (*s.eq));
    for (auto* other : { static_cast<te::Plugin*> (send), static_cast<te::Plugin*> (input), static_cast<te::Plugin*> (s.keys->getVolumePlugin()),
                         static_cast<te::Plugin*> (master.get()), s.synth.get() })
    {
        CAPTURE (other->getName());
        CHECK_FALSE (instruments::isMovableEffect (*other));
        CHECK (instruments::placeUserPlugin (*other, *s.other, 0, false) == nullptr);
        CHECK (instruments::placeUserPlugin (*other, *s.other, 0, true) == nullptr);
    }
    CHECK (instruments::userPlugins (*s.other).isEmpty());
    CHECK (s.order (*s.keys).joinIntoString (",") == "synth,eq,reverb,delay");
}

TEST_CASE ("inserts: a lane open for a moved effect shows on the track it goes to")
{
    InsertsSong s;
    auto* gain = s.eq->getAutomatableParameters()[0];
    const auto key = s.eq->itemID.toString() + "/" + gain->paramID;
    automation::setShown (*s.keys, key, true);

    s.song->getEdit().getUndoManager().beginNewTransaction();
    REQUIRE (instruments::placeUserPlugin (*s.eq, *s.other, 0, false) != nullptr);
    CHECK (automation::shownLanes (*s.other).contains (key));

    // A copy has its own parameters: nothing of the original's opens for it.
    REQUIRE (instruments::placeUserPlugin (*s.reverb, *s.other, 0, true) != nullptr);
    CHECK (automation::shownLanes (*s.other).size() == 1);
}
