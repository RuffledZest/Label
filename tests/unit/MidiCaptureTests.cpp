// Capture MIDI (daw/MidiCapture): which notes make the latest take, and where they land. Driven
// with events made by hand (the test engine opens no MIDI devices); the real path, from musical
// typing to a captured clip, is tests/e2e/midi-capture-test.mjs.
#include "TestHelpers.h"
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
