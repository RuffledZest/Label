// The Chords effect (dsp/Chords): which notes each key plays, whatever the block size; its place
// before the arpeggiator and the instrument; and the song's key, which it follows.
#include "TestHelpers.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/SongKey.h"
#include "dsp/Chords.h"

#include <map>

using namespace label;
using namespace label::test;

namespace
{
    struct Key { double from, to; int note; };
    struct Heard { double at; bool on; int note; };

    /** Plays keys (seconds) through it in blocks of `block` seconds. */
    std::vector<Heard> play (const ChordMaker::Settings& s, const std::vector<Key>& keys, double length = 2.0, double block = 0.01)
    {
        std::vector<std::pair<double, juce::MidiMessage>> events;
        for (const auto& k : keys)
        {
            events.push_back ({ k.from, juce::MidiMessage::noteOn (1, k.note, 0.8f) });
            events.push_back ({ k.to, juce::MidiMessage::noteOff (1, k.note) });
        }
        std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

        ChordMaker maker;
        std::vector<Heard> heard;
        size_t next = 0;
        for (int n = 0; n * block < length; ++n)
        {
            te::MidiMessageArray in, out;
            for (; next < events.size() && events[next].first < (n + 1) * block; ++next)
                in.addMidiMessage (events[next].second, juce::jmax (0.0, events[next].first - n * block), te::MPESourceID());
            maker.process (s, block, in, out);
            double last = 0.0;
            for (const auto& m : out)
            {
                CHECK (m.getTimeStamp() >= last); // in order, within the block
                CHECK (m.getTimeStamp() <= block);
                last = m.getTimeStamp();
                heard.push_back ({ n * block + m.getTimeStamp(), m.isNoteOn(), m.getNoteNumber() });
            }
        }
        return heard;
    }

    std::vector<int> notes (const ChordMaker::Settings& s, int key)
    {
        const auto made = ChordMaker::notesFor (s, key);
        return { made.note.begin(), made.note.begin() + made.size };
    }

    /** Every note is ended before it is struck again, and at the end nothing sounds. */
    void checkEnded (const std::vector<Heard>& heard)
    {
        std::map<int, int> on;
        for (const auto& h : heard)
        {
            on[h.note] += h.on ? 1 : -1;
            CHECK (on[h.note] >= 0);
            CHECK (on[h.note] <= 1);
        }
        for (const auto& [note, count] : on)
            CHECK_MESSAGE (count == 0, note);
    }

    using List = std::vector<int>;
}

TEST_CASE ("chords: one key plays the song key's chord on it, in each shape")
{
    ChordMaker::Settings s;
    s.shape = ChordMaker::rootFirst;
    CHECK (notes (s, 60) == List { 60, 64, 67 }); // C
    CHECK (notes (s, 62) == List { 62, 65, 69 }); // D minor
    CHECK (notes (s, 71) == List { 71, 74, 77 }); // B diminished
    CHECK (notes (s, 61) == List { 60, 64, 67 }); // C sharp isn't in the key: C's
    s.chord = 1;
    CHECK (notes (s, 67) == List { 67, 71, 74, 77 }); // G7
    s.chord = 0;

    s.shape = ChordMaker::firstInversion;
    CHECK (notes (s, 60) == List { 64, 67, 72 });
    s.shape = ChordMaker::secondInversion;
    CHECK (notes (s, 60) == List { 67, 72, 76 });

    // Close together: each chord within the octave above the key's root.
    s.shape = ChordMaker::smooth;
    CHECK (notes (s, 60) == List { 60, 64, 67 });
    CHECK (notes (s, 65) == List { 60, 65, 69 });
    CHECK (notes (s, 67) == List { 62, 67, 71 });
    CHECK (notes (s, 69) == List { 60, 64, 69 });
    CHECK (notes (s, 72) == List { 72, 76, 79 });

    s.bass = true;
    CHECK (notes (s, 65) == List { 53, 60, 65, 69 });
    s.bass = false;

    // A chord of one kind is the same on any key, and the ends of the keyboard cut it.
    s.shape = ChordMaker::rootFirst;
    s.chord = 5;
    CHECK (notes (s, 61) == List { 61, 64, 68, 71 });
    CHECK (notes (s, 122) == List { 122, 125 });
    s.chord = 12;
    s.shape = ChordMaker::smooth;
    CHECK (notes (s, 60) == List { 60, 72 }); // an octave stays one
}

TEST_CASE ("chords: keys that share a note, strums and quick keys leave nothing sounding")
{
    ChordMaker::Settings s;
    s.shape = ChordMaker::rootFirst;

    // C and E minor share E and G: letting go of C must not end them.
    const auto heard = play (s, { { 0.1, 0.5, 60 }, { 0.3, 1.0, 64 } });
    checkEnded (heard);
    for (const auto& h : heard)
        if (! h.on && h.at > 0.45 && h.at < 0.55)
            CHECK (h.note == 60);

    s.strum = 0.1;
    const auto strummed = play (s, { { 0.1, 0.5, 60 } });
    checkEnded (strummed);
    REQUIRE (strummed.size() == 6);
    CHECK (strummed[0].at == doctest::Approx (0.1));
    CHECK (strummed[1].at == doctest::Approx (0.15));
    CHECK (strummed[2].at == doctest::Approx (0.2));

    // Let go before the strum is over: the rest isn't played late.
    const auto quick = play (s, { { 0.1, 0.12, 60 } });
    checkEnded (quick);
    CHECK (quick.size() == 2);
}

TEST_CASE ("chords: the block size changes nothing")
{
    ChordMaker::Settings s;
    s.chord = 1;
    s.bass = true;
    s.strum = 0.07;
    const std::vector<Key> keys { { 0.013, 0.41, 60 }, { 0.05, 0.9, 65 }, { 0.41, 1.2, 60 }, { 0.7, 0.73, 67 } };
    const auto expected = play (s, keys, 2.0, 0.0029);
    for (const auto block : { 0.0107, 0.0213, 0.25 })
    {
        const auto heard = play (s, keys, 2.0, block);
        checkEnded (heard);
        REQUIRE (heard.size() == expected.size());
        for (size_t i = 0; i < heard.size(); ++i)
        {
            CHECK (heard[i].note == expected[i].note);
            CHECK (heard[i].on == expected[i].on);
            CHECK (heard[i].at == doctest::Approx (expected[i].at));
        }
    }
}

TEST_CASE ("chords: before the arpeggiator, whichever was added first")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));
    instruments::appendUserPlugin (*track, effects::create (edit, "arpeggiator"));
    auto chords = effects::create (edit, "chords");
    REQUIRE (chords != nullptr);
    CHECK (effects::isMidi (*chords));
    instruments::appendUserPlugin (*track, chords);

    juce::StringArray order;
    for (auto* p : instruments::userPlugins (*track))
        order.add (p->getPluginType());
    CHECK (order.joinIntoString (",") == "labelChords,labelArpeggiator,4osc");
}

TEST_CASE ("chords: a rendered track sounds the chord, follows the song's key, and is saved")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));
    auto clip = track->insertMIDIClip ("One note", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
    clip->getSequence().addNote (60, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (4.0), 100, 0, nullptr);

    // How loud a note's own pitch is in the render, by correlating with a sine at it.
    const auto levels = [&]
    {
        TempFolder temp;
        const auto out = temp.dir.getChildFile ("chord.wav");
        REQUIRE (te::Renderer::renderToFile (edit, out, false));
        double rate = 0.0;
        const auto audio = readAudio (out, &rate);
        std::map<int, double> found;
        for (const int note : { 60, 63, 64, 67 })
        {
            const auto step = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz (note) / rate;
            double re = 0.0, im = 0.0;
            const auto count = juce::jmin (audio.getNumSamples(), (int) rate);
            for (int i = 0; i < count; ++i)
            {
                re += audio.getSample (0, i) * std::cos (step * i);
                im += audio.getSample (0, i) * std::sin (step * i);
            }
            found[note] = std::sqrt (re * re + im * im) / count;
        }
        return found;
    };

    const auto plain = levels();
    instruments::appendUserPlugin (*track, effects::create (edit, "chords"));
    const auto major = levels(); // no key: C major
    CHECK (major.at (64) > 4.0 * plain.at (64));
    CHECK (major.at (64) > 4.0 * major.at (63));

    songkey::setKey (edit, songkey::Key { 0, "Minor" }, nullptr);
    const auto minor = levels();
    CHECK (minor.at (63) > 4.0 * minor.at (64));
    CHECK (minor.at (67) > 4.0 * plain.at (67));

    const auto json = song->toJson();
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    auto* again = te::getAudioTracks (reopened->getEdit())[0];
    REQUIRE (again != nullptr);
    CHECK (again->pluginList[0]->getPluginType() == "labelChords");
}
