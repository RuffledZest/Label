// The arpeggiator (dsp/Arpeggiator): which notes it plays when, whatever the block size, and its
// place before the instrument.
#include "TestHelpers.h"
#include "daw/Channel.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "dsp/Arpeggiator.h"

using namespace label;
using namespace label::test;

namespace
{
    struct Key { double from, to; int note; };
    struct Heard { double at; bool on; int note; };

    /** Plays keys through it for `beats`, in blocks of `block` beats, at 120 BPM. */
    std::vector<Heard> play (const Arpeggiator::Settings& s, const std::vector<Key>& keys, double beats, double block = 0.0232, bool playing = true, double from = 0.0)
    {
        Arpeggiator arp;
        std::vector<Heard> heard;
        for (double b = from; b < from + beats; b += block)
        {
            te::MidiMessageArray in, out;
            std::vector<std::pair<double, juce::MidiMessage>> events;
            for (const auto& k : keys)
            {
                if (k.to >= b && k.to < b + block)
                    events.push_back ({ k.to, juce::MidiMessage::noteOff (1, k.note) });
                if (k.from >= b && k.from < b + block)
                    events.push_back ({ k.from, juce::MidiMessage::noteOn (1, k.note, 0.8f) });
            }
            std::stable_sort (events.begin(), events.end(), [] (const auto& x, const auto& y) { return x.first < y.first; });
            for (const auto& [at, m] : events)
                in.addMidiMessage (m, (at - b) * 0.5, te::MPESourceID());

            arp.process (s, { b, block, block * 0.5, playing }, in, out);
            double last = 0.0;
            for (const auto& m : out)
            {
                CHECK (m.getTimeStamp() >= last); // in order, within the block
                CHECK (m.getTimeStamp() <= block * 0.5 + 1.0e-9);
                last = m.getTimeStamp();
                heard.push_back ({ b + m.getTimeStamp() * 2.0, m.isNoteOn(), m.getNoteNumber() });
            }
        }
        return heard;
    }

    std::vector<int> notes (const std::vector<Heard>& heard)
    {
        std::vector<int> n;
        for (const auto& h : heard)
            if (h.on)
                n.push_back (h.note);
        return n;
    }

    /** Every note is ended before it is played again, and at the end nothing sounds. */
    bool allEnded (const std::vector<Heard>& heard)
    {
        std::map<int, int> open;
        for (const auto& h : heard)
        {
            open[h.note] += h.on ? 1 : -1;
            if (open[h.note] < 0 || open[h.note] > 1)
                return false;
        }
        return std::all_of (open.begin(), open.end(), [] (const auto& o) { return o.second == 0; });
    }

    const std::vector<Key> chord { { 0.0, 2.0, 64 }, { 0.0, 2.0, 60 }, { 0.0, 2.0, 67 } };
}

TEST_CASE ("an arpeggiated chord plays its notes on the song's steps, in each order")
{
    Arpeggiator::Settings s;
    const auto up = play (s, chord, 3.0);
    CHECK (notes (up) == std::vector<int> { 60, 64, 67, 60, 64, 67, 60, 64 });
    CHECK (allEnded (up));
    CHECK (up[0].at == doctest::Approx (0.0));
    CHECK (up[1].at == doctest::Approx (0.125)); // half a step long
    CHECK (up[2].at == doctest::Approx (0.25));

    const auto in = [&] (int order, int octaves = 1) { s.order = order; s.octaves = octaves; return notes (play (s, chord, 3.0)); };
    CHECK (in (Arpeggiator::down) == std::vector<int> { 67, 64, 60, 67, 64, 60, 67, 64 });
    CHECK (in (Arpeggiator::upDown) == std::vector<int> { 60, 64, 67, 64, 60, 64, 67, 64 });
    CHECK (in (Arpeggiator::asPlayed) == std::vector<int> { 64, 60, 67, 64, 60, 67, 64, 60 });
    CHECK (in (Arpeggiator::up, 2) == std::vector<int> { 60, 64, 67, 72, 76, 79, 60, 64 });
    CHECK (in (Arpeggiator::chord).size() == 24);
    CHECK (in (Arpeggiator::random, 2) == in (Arpeggiator::random, 2)); // an export is what was heard
}

TEST_CASE ("the block size changes nothing the arpeggiator plays")
{
    Arpeggiator::Settings s;
    s.swing = 0.5;
    s.octaves = 2;
    s.gate = 1.0;
    const auto a = play (s, chord, 3.0, 0.0116), b = play (s, chord, 3.0, 0.11), c = play (s, chord, 3.0, 1.0 / 3.0);
    REQUIRE (a.size() == b.size());
    REQUIRE (a.size() == c.size());
    for (size_t i = 0; i < a.size(); ++i)
    {
        CHECK (a[i].note == b[i].note);
        CHECK (a[i].at == doctest::Approx (b[i].at).epsilon (0.0001));
        CHECK (a[i].note == c[i].note);
        CHECK (a[i].at == doctest::Approx (c[i].at).epsilon (0.0001));
    }
    CHECK (allEnded (a));
    CHECK (a[2].at == doctest::Approx (0.3125)); // the second step, half of half a step late
}

TEST_CASE ("a chord that just misses its step still gets it; one well after it waits")
{
    Arpeggiator::Settings s;
    const auto late = play (s, { { 0.03, 0.4, 60 } }, 1.0);
    REQUIRE (late.size() >= 2);
    CHECK (late[0].at == doctest::Approx (0.03));
    CHECK (late[1].at == doctest::Approx (0.125));
    const auto waits = play (s, { { 0.1, 0.4, 60 } }, 1.0);
    CHECK (waits[0].at == doctest::Approx (0.25));
}

TEST_CASE ("with the song stopped, the steps start at the first key")
{
    Arpeggiator::Settings s;
    const auto heard = play (s, { { 0.33, 1.33, 60 } }, 2.0, 0.0232, false);
    CHECK (heard[0].at == doctest::Approx (0.33));
    CHECK (heard[2].at == doctest::Approx (0.58));
    CHECK (notes (heard).size() == 4);
    CHECK (allEnded (heard));
}

TEST_CASE ("Hold keeps a chord going until another is played")
{
    Arpeggiator::Settings s;
    s.hold = true;
    const auto heard = notes (play (s, { { 0.0, 0.2, 60 }, { 1.0, 1.2, 72 } }, 1.9)); // the step at beat 2 left out
    CHECK (heard == std::vector<int> { 60, 60, 60, 60, 72, 72, 72, 72 });
}

TEST_CASE ("a jump ends what sounds and forgets the keys of where it was")
{
    Arpeggiator arp;
    Arpeggiator::Settings s;
    te::MidiMessageArray in, out, nothing;
    in.addMidiMessage (juce::MidiMessage::noteOn (1, 60, 0.8f), 0.0, te::MPESourceID());
    arp.process (s, { 0.0, 0.05, 0.025, true }, in, out);
    REQUIRE (out.size() == 1);
    out.clear();
    arp.process (s, { 8.0, 0.05, 0.025, true }, nothing, out);
    REQUIRE (out.size() == 1);
    CHECK (out[0].isNoteOff());
}

TEST_CASE ("an arpeggiator stays before the instrument, which every way of adding respects")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));
    instruments::appendUserPlugin (*track, effects::create (edit, "eq"));
    auto arp = effects::create (edit, "arpeggiator");
    REQUIRE (arp != nullptr);
    instruments::appendUserPlugin (*track, arp);
    channel::ensureInput (*track);

    const auto order = [&]
    {
        juce::StringArray names;
        for (auto* p : track->pluginList)
            names.add (p->getPluginType());
        return names.joinIntoString (",");
    };
    CHECK (order().startsWith ("labelArpeggiator,4osc,labelChannelInput,"));

    instruments::replace (*track, instruments::create (edit, "drums"), "Drums");
    CHECK (order().startsWith ("labelArpeggiator,labelDrums,"));
    CHECK (! instruments::isMovableEffect (*arp));

    auto* eq = instruments::userPlugins (*track).getLast();
    instruments::placeUserPlugin (*eq, *track, 0, false);
    CHECK (order().startsWith ("labelArpeggiator,labelDrums,")); // not before either
}

TEST_CASE ("a sixteenth is a sixteenth in 6/8 too, where the song's beats are eighths")
{
    CHECK (ArpeggiatorPlugin::stepBeats (5, 4) == doctest::Approx (0.25));
    CHECK (ArpeggiatorPlugin::stepBeats (5, 8) == doctest::Approx (0.5));
    CHECK (ArpeggiatorPlugin::stepBeats (3, 2) == doctest::Approx (0.25));
}

TEST_CASE ("a track with an arpeggiator renders its chord as separate notes, and saves it")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "pluck"));
    auto clip = track->insertMIDIClip ("Chord", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
    clip->getSequence().addNote (60, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (4.0), 100, 0, nullptr);

    const auto hits = [&]
    {
        TempFolder temp;
        const auto out = temp.dir.getChildFile ("arp.wav");
        REQUIRE (te::Renderer::renderToFile (edit, out, false));
        const auto audio = readAudio (out);
        // How often the sound starts again: the level of 20 ms well above the 20 ms before.
        int count = 0;
        float before = 0.0f;
        for (int at = 0; at + 882 < audio.getNumSamples(); at += 882)
        {
            const auto now = audio.getMagnitude (0, at, 882);
            if (now > 0.05f && now > before * 1.6f)
                ++count;
            before = now;
        }
        return count;
    };

    const auto plain = hits();
    auto arp = effects::create (edit, "arpeggiator");
    instruments::appendUserPlugin (*track, arp);
    CHECK (effects::setParameter (*arp, "rate", 3.0f)); // eighths: eight in four beats
    CHECK (plain <= 2);
    CHECK (hits() >= 7);

    const auto json = song->toJson();
    CHECK (json["tracks"][0]["plugins"][0]["type"].toString() == "labelArpeggiator");

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    auto* again = te::getAudioTracks (reopened->getEdit())[0];
    REQUIRE (again != nullptr);
    REQUIRE (again->pluginList.size() > 1);
    CHECK (again->pluginList[0]->getPluginType() == "labelArpeggiator");
    CHECK (again->pluginList[0]->getAutomatableParameterByID ("rate")->getCurrentValue() == 3.0f);
    CHECK (again->pluginList[1]->isSynth());
}
