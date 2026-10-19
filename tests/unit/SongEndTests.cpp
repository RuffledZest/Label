// The song's end marker, looping and the metronome (daw/SongEnd.h).
#include "TestHelpers.h"
#include "daw/Exporter.h"
#include "daw/Project.h"
#include "daw/SongEnd.h"

using namespace label;
using namespace label::test;

namespace
{
    std::unique_ptr<Project> songWithTone (const juce::File& folder, double start, double seconds)
    {
        auto song = Project::createUntitled (engine());
        juce::StringArray errors;
        REQUIRE (song->importAudio ({ writeSine (folder.getChildFile ("Tone.wav"), seconds, 220.0, 0.5f) },
                                    nullptr, tracktion::TimePosition::fromSeconds (start), errors).size() == 1);
        return song;
    }
}

TEST_CASE ("the song's end follows the last clip until it is placed")
{
    TempFolder temp;

    SUBCASE ("an empty song ends after four bars")
    {
        auto song = Project::createUntitled (engine());
        song->getEdit().tempoSequence.getTempo (0)->setBpm (120.0);
        CHECK (songend::effectiveEnd (song->getEdit()) == doctest::Approx (8.0)); // 4 bars of 4/4 at 120
        CHECK_FALSE (songend::manualEnd (song->getEdit()).has_value());
    }

    auto song = songWithTone (temp.dir, 1.0, 2.0);
    auto& edit = song->getEdit();

    // Clip ends at 3 s: the automatic end is 4 s later.
    CHECK (songend::effectiveEnd (edit) == doctest::Approx (3.0 + songend::autoPaddingSeconds));

    SUBCASE ("placed, it stays put and is undoable")
    {
        auto& um = edit.getUndoManager();
        um.beginNewTransaction();
        songend::setManualEnd (edit, 2.0, &um);
        CHECK (songend::effectiveEnd (edit) == doctest::Approx (2.0));

        um.beginNewTransaction();
        um.undo();
        CHECK_FALSE (songend::manualEnd (edit).has_value());
        CHECK (songend::effectiveEnd (edit) == doctest::Approx (7.0));
    }

    SUBCASE ("the transport loops from the start to the end")
    {
        songend::setManualEnd (edit, 2.5, nullptr);
        songend::sync (edit);
        auto& transport = edit.getTransport();
        CHECK (transport.looping.get());
        CHECK (transport.getLoopRange().getStart().inSeconds() == doctest::Approx (0.0));
        CHECK (transport.getLoopRange().getEnd().inSeconds() == doctest::Approx (2.5));

        songend::setLooping (edit, false);
        songend::sync (edit);
        CHECK_FALSE (transport.looping.get());
    }

    SUBCASE ("end, loop, metronome and count-in are saved with the song")
    {
        songend::setManualEnd (edit, 5.25, nullptr);
        songend::setLooping (edit, false);
        songend::setMetronome (edit, true);
        songend::setCountIn (edit, true);

        const auto saved = song->toJson();
        CHECK ((double) saved["playback"]["end"] == doctest::Approx (5.25));

        juce::StringArray warnings;
        juce::String error;
        auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &saved);
        REQUIRE (reopened != nullptr);
        CHECK (songend::manualEnd (reopened->getEdit()).value_or (0) == doctest::Approx (5.25));
        CHECK_FALSE (songend::isLooping (reopened->getEdit()));
        CHECK (songend::isMetronomeOn (reopened->getEdit()));
        CHECK (songend::isCountInOn (reopened->getEdit()));
    }

    SUBCASE ("older songs (no playback settings) get an automatic end, looping, no metronome")
    {
        auto saved = song->toJson();
        saved.getDynamicObject()->removeProperty ("playback");

        juce::StringArray warnings;
        juce::String error;
        auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &saved);
        REQUIRE (reopened != nullptr);
        CHECK_FALSE (songend::manualEnd (reopened->getEdit()).has_value());
        CHECK (songend::isLooping (reopened->getEdit()));
        CHECK_FALSE (songend::isMetronomeOn (reopened->getEdit()));
        CHECK_FALSE (songend::isCountInOn (reopened->getEdit()));
    }
}

TEST_CASE ("an export stops at a placed end marker")
{
    TempFolder temp;
    auto song = songWithTone (temp.dir, 0.0, 3.0);

    Exporter exporter;
    Exporter::Settings s;
    s.endSeconds = 1.5;
    bool done = false;
    juce::File written;
    exporter.start (song->getEdit(), s, temp.dir.getChildFile ("cut.wav"), [] (float) {},
                    [&] (juce::Result r, juce::File f) { CHECK (r.wasOk()); written = f; done = true; });
    REQUIRE (waitFor ([&] { return done; }, 30000));

    double rate = 0;
    const auto audio = readAudio (written, &rate);
    CHECK ((double) audio.getNumSamples() / rate == doctest::Approx (1.5).epsilon (0.02));
}

TEST_CASE ("the metronome is never exported")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Silence.wav"), 2.0, 220.0, 0.0f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    songend::setMetronome (song->getEdit(), true);

    Exporter exporter;
    Exporter::Settings s;
    s.tailSeconds = 0.5;
    bool done = false;
    juce::File written;
    exporter.start (song->getEdit(), s, temp.dir.getChildFile ("quiet.wav"), [] (float) {},
                    [&] (juce::Result r, juce::File f) { CHECK (r.wasOk()); written = f; done = true; });
    REQUIRE (waitFor ([&] { return done; }, 30000));

    const auto audio = readAudio (written);
    REQUIRE (audio.getNumSamples() > 0);
    CHECK (audio.getMagnitude (0, audio.getNumSamples()) < 1.0e-4f);
}
