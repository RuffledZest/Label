// Capture MIDI (daw/MidiCapture): which notes make the latest take, and where they land. Driven
// with events made by hand (the test engine opens no MIDI devices); the real path, from musical
// typing to a captured clip, is tests/e2e/midi-capture-test.mjs.
#include "TestHelpers.h"
#include "daw/ClipLoop.h"
#include "daw/Controllers.h"
#include "daw/MidiCapture.h"
#include "daw/Project.h"

using namespace label;
using midicapture::Event;

namespace
{
    Event on (int note, double wall, bool rolling = false, double songTime = 0, int velocity = 100)
    {
        return { note, velocity, wall, songTime, rolling, 0 };
    }

    Event off (int note, double wall, bool rolling = false, double songTime = 0)
    {
        return { note, 0, wall, songTime, rolling, 0 };
    }

    Event moved (int controller, int value, double wall)
    {
        return { 0, 0, wall, 0, false, 0, controller, value << 7 };
    }

    /** "64@8=127 ..." */
    juce::String text (const std::vector<midicapture::Control>& controls)
    {
        juce::StringArray all;
        for (const auto& c : controls)
            all.add (juce::String (c.type) + "@" + juce::String (c.time, 2) + "=" + juce::String (c.value >> 7));
        return all.joinIntoString (" ");
    }

    std::vector<Event> played (std::initializer_list<Event> events)
    {
        midicapture::Recorder recorder;   // numbers the takes (a start or stop begins a new one)
        for (auto e : events)
            recorder.add (e);
        return recorder.events();
    }
}

TEST_CASE ("Capture MIDI: notes played while stopped land from the playhead, spaced as played")
{
    const auto notes = midicapture::latestTake (played ({ on (60, 100.0), off (60, 100.5), on (64, 101.0, false, 0, 80), off (64, 101.25) }),
                                                 8.0, 105.0);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].pitch == 60);
    CHECK (notes[0].start == doctest::Approx (8.0));
    CHECK (notes[0].length == doctest::Approx (0.5));
    CHECK (notes[1].pitch == 64);
    CHECK (notes[1].start == doctest::Approx (9.0));
    CHECK (notes[1].length == doctest::Approx (0.25));
    CHECK (notes[1].velocity == 80);
}

TEST_CASE ("Capture MIDI: notes played while the song played land where the song was")
{
    const auto notes = midicapture::latestTake (played ({ on (60, 50.0, true, 12.0), off (60, 50.4, true, 12.4),
                                                          on (62, 51.0, true, 13.0), off (62, 51.5, true, 13.5) }),
                                                 0.0, 60.0);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].start == doctest::Approx (12.0));
    CHECK (notes[0].length == doctest::Approx (0.4));
    CHECK (notes[1].start == doctest::Approx (13.0));
}

TEST_CASE ("Capture MIDI: the latest take is the last stretch of playing, not what came before")
{
    // Played while stopped, then along with the song: the take is the second part only. And the
    // other way round.
    auto notes = midicapture::latestTake (played ({ on (48, 10.0), off (48, 10.2),
                                                    on (72, 20.0, true, 4.0), off (72, 20.5, true, 4.5) }),
                                          0.0, 30.0);
    REQUIRE (notes.size() == 1);
    CHECK (notes[0].pitch == 72);
    CHECK (notes[0].start == doctest::Approx (4.0));

    notes = midicapture::latestTake (played ({ on (72, 20.0, true, 4.0), off (72, 20.5, true, 4.5),
                                               on (48, 30.0), off (48, 30.2) }),
                                     2.0, 40.0);
    REQUIRE (notes.size() == 1);
    CHECK (notes[0].pitch == 48);
    CHECK (notes[0].start == doctest::Approx (2.0));
}

TEST_CASE ("Capture MIDI: while stopped, a pause begins a new take, so an earlier try isn't captured")
{
    // Two tries, seven seconds of nothing between them; the rest inside the second is part of it.
    const auto events = played ({ moved (64, 127, 9.0), on (60, 10.0), off (60, 11.0),
                                  on (62, 18.0), off (62, 19.0), on (64, 22.0), off (64, 23.0) });
    const auto notes = midicapture::latestTake (events, 4.0, 60.0);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].pitch == 62);
    CHECK (notes[0].start == doctest::Approx (4.0)); // from the playhead, not seven seconds after it
    CHECK (notes[1].start == doctest::Approx (8.0));
    // The pedal pressed before the first try is still down.
    CHECK (text (midicapture::latestControls (events, 4.0, 60.0)).startsWith ("64@4.00=127"));

    // A long note isn't a pause.
    CHECK (midicapture::latestTake (played ({ on (60, 10.0), on (64, 18.0), off (64, 19.0), off (60, 19.0) }), 0.0, 60.0).size() == 2);

    // With the song playing, a long rest is music: the notes are where the song was.
    CHECK (midicapture::latestTake (played ({ on (60, 10.0, true, 0.0), off (60, 11.0, true, 1.0),
                                              on (62, 30.0, true, 20.0), off (62, 31.0, true, 21.0) }), 0.0, 60.0).size() == 2);
}

TEST_CASE ("Capture MIDI: a held note ends now, a repeated one ends where it's pressed again, stray note-offs are ignored")
{
    const auto notes = midicapture::latestTake (played ({ off (59, 0.5), on (60, 1.0), on (60, 1.5), off (60, 1.75), on (67, 2.0) }),
                                                 0.0, 3.0);
    REQUIRE (notes.size() == 3);
    CHECK (notes[0].length == doctest::Approx (0.5));    // pressed again at 1.5
    CHECK (notes[1].length == doctest::Approx (0.25));
    CHECK (notes[2].pitch == 67);
    CHECK (notes[2].length == doctest::Approx (1.0));    // still held at 3.0
}

TEST_CASE ("Capture MIDI: a note held across a loop's end keeps its played length")
{
    // Looping 4..8 s: pressed at song 7.5, let go after the loop jumped back (song 4.5).
    const auto notes = midicapture::latestTake (played ({ on (60, 10.0, true, 7.5), off (60, 11.0, true, 4.5) }), 0.0, 12.0);
    REQUIRE (notes.size() == 1);
    CHECK (notes[0].start == doctest::Approx (7.5));
    CHECK (notes[0].length == doctest::Approx (1.0));
}

TEST_CASE ("Capture MIDI: nothing played, nothing to capture; clearing forgets the take")
{
    CHECK (midicapture::latestTake ({}, 0.0, 1.0).empty());
    CHECK (midicapture::latestTake (played ({ off (60, 1.0) }), 0.0, 2.0).empty());

    midicapture::Recorder recorder;
    recorder.add (on (60, 1.0));
    CHECK (recorder.events().size() == 1);
    recorder.clear();
    CHECK (recorder.events().empty());
}

TEST_CASE ("Capture MIDI: a song's MIDI input can be listened to and let go, with or without devices")
{
    auto song = Project::createUntitled (test::engine());
    auto& edit = song->getEdit();
    edit.getTransport().ensureContextAllocated();

    midicapture::Recorder recorder;
    recorder.attach (edit);
    recorder.attach (edit);   // again: harmless
    recorder.detach();
    recorder.detach();
}

TEST_CASE ("Capture MIDI: the pedals and wheels come along; other knobs don't")
{
    // Down before the first note and up between two; the modulation wheel; a volume knob.
    CHECK (text (midicapture::latestControls (played ({ moved (64, 127, 99.0), on (60, 100.0), moved (7, 90, 100.1), moved (1, 40, 100.2),
                                                        off (60, 100.5), moved (64, 0, 100.75), on (62, 101.0), off (62, 101.5), moved (1, 80, 103.0) }), 8.0, 110.0))
           == "64@8.00=127 1@8.20=40 64@8.75=0");

    // Let go after the last note: the pedal comes up when it did. Never let go: at the last note's end.
    CHECK (text (midicapture::latestControls (played ({ on (60, 100.0), moved (64, 127, 100.1), off (60, 100.5), moved (64, 0, 101.5) }), 0.0, 110.0)) == "64@0.10=127 64@1.50=0");
    CHECK (text (midicapture::latestControls (played ({ on (60, 100.0), moved (64, 127, 100.1), off (60, 100.5) }), 0.0, 110.0)) == "64@0.10=127 64@0.50=0");

    // The notes are the same with or without them, and a pedal alone is nothing played.
    CHECK (midicapture::latestTake (played ({ moved (64, 127, 99.0), on (60, 100.0), moved (64, 0, 100.2), off (60, 100.5) }), 0.0, 110.0).size() == 1);
    CHECK (midicapture::latestControls (played ({ moved (64, 127, 99.0) }), 0.0, 110.0).empty());

    // A wheel's quick moves are thinned to the latest; a pedal's never.
    CHECK (played ({ moved (1, 10, 1.000), moved (1, 20, 1.002), moved (1, 30, 1.004), moved (1, 40, 1.010) }).size() == 2);
    CHECK (played ({ moved (64, 127, 1.000), moved (64, 0, 1.002) }).size() == 2);
}

TEST_CASE ("Capture MIDI: a note still held ends now, whichever clock its press was stamped with")
{
    for (const auto apart : { 5000.0, -3.0, 0.0 }) // the audio device's clock, against the computer's
    {
        midicapture::Recorder recorder;
        const auto stamp = juce::Time::getMillisecondCounterHiRes() * 0.001 + apart;
        CHECK (recorder.heardAt (stamp) == stamp);
        recorder.add (on (60, stamp));
        juce::Thread::sleep (120);

        const auto notes = midicapture::latestTake (recorder.events(), 0.0, recorder.now());
        REQUIRE (notes.size() == 1);
        CHECK (notes[0].length > 0.1);
        CHECK (notes[0].length < 5.0); // a busy PC sleeps longer
    }

    // One without a stamp is played as it comes in, on the same clock as the others.
    midicapture::Recorder recorder;
    recorder.heardAt (juce::Time::getMillisecondCounterHiRes() * 0.001 + 5000.0);
    CHECK (std::abs (recorder.heardAt (0.0) - recorder.now()) < 1.0);
}

TEST_CASE ("Capture MIDI: over a clip, a take goes into it or replaces it, as a recording does")
{
    auto song = Project::createUntitled (test::engine());
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    const auto at = [&] (double beat) { return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)); };
    const auto notesOf = [] (te::MidiClip& clip)
    {
        juce::StringArray all;
        for (auto* n : clip.getSequence().getNotes())
            all.add (juce::String (n->getNoteNumber()) + "@" + juce::String (n->getStartBeat().inBeats(), 2));
        all.sort (false);
        return all.joinIntoString (" ");
    };
    midicapture::Phrase phrase { { { 72, 5.5, 1.0, 100 }, { 74, 9.25, 0.5, 100 } }, { { 64, 5.75, 127 << 7 }, { 64, 9.75, 0 } } };

    // Over nothing: a clip of its own, on whole beats.
    auto* own = midicapture::putOn (*track, phrase, false, um);
    REQUIRE (own != nullptr);
    CHECK (own->getStartBeat().inBeats() == doctest::Approx (5.0));
    CHECK (own->getEndBeat().inBeats() == doctest::Approx (10.0));
    CHECK (notesOf (*own) == "72@0.50 74@4.25");
    CHECK (juce::JSON::toString (controllers::toJson (*own)["cc64"], true) == "[0.75, 127, 4.75, 0]");
    own->removeFromParent();

    // Over a clip: into it, and it gets longer to hold it all.
    auto clip = track->insertMIDIClip ("Part", { at (4.0), at (8.0) }, nullptr);
    REQUIRE (clip != nullptr);
    clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, &um);
    CHECK (midicapture::putOn (*track, phrase, false, um) == clip.get());
    CHECK (track->getClips().size() == 1);
    CHECK (notesOf (*clip) == "60@1.00 72@1.50 74@5.25");
    CHECK (clip->getStartBeat().inBeats() == doctest::Approx (4.0));
    CHECK (clip->getEndBeat().inBeats() == doctest::Approx (10.0));

    // Starting before it: the clip starts earlier, and its own notes stay where they were.
    CHECK (midicapture::putOn (*track, { { { 48, 2.5, 3.0, 100 } }, {} }, false, um) == clip.get());
    CHECK (clip->getStartBeat().inBeats() == doctest::Approx (2.0));
    juce::StringArray placed;
    const auto zero = edit.tempoSequence.toBeats (clip->getPosition().getStartOfSource()).inBeats();
    for (auto* n : clip->getSequence().getNotes())
        placed.add (juce::String (n->getNoteNumber()) + "@" + juce::String (zero + n->getStartBeat().inBeats(), 2));
    placed.sort (false);
    CHECK (placed.joinIntoString (" ") == "48@2.50 60@5.00 72@5.50 74@9.25");

    SUBCASE ("replacing: what was there goes")
    {
        auto* made = midicapture::putOn (*track, phrase, true, um);
        REQUIRE (made != nullptr);
        CHECK (made != clip.get());
        CHECK (notesOf (*made) == "72@0.50 74@4.25");
        for (auto* other : track->getClips())
            CHECK ((other == made || other->getEndBeat().inBeats() <= 5.0 + 1.0e-6 || other->getStartBeat().inBeats() >= 10.0 - 1.0e-6));
    }
    SUBCASE ("over a muted clip: one of its own")
    {
        clip->setMuted (true);
        CHECK (midicapture::putOn (*track, phrase, false, um) != clip.get());
    }
    SUBCASE ("over one that repeats: one of its own")
    {
        cliploop::loopTo (*clip, at (30.0));
        REQUIRE (cliploop::loops (*clip));
        CHECK (midicapture::putOn (*track, phrase, false, um) != clip.get());
    }
}
