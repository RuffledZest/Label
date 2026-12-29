// The song's tempo map (engine/daw/Tempo; Vocal Pro step 6): editing it, content staying on its
// beats, saving and opening, and a vocal phrase sung across a tempo change.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/SongEnd.h"
#include "daw/Tempo.h"
#include "daw/Vocals.h"
#include "vocal/utau/Synthesizer.h"
#include "vocal/utau/Voicebank.h"

using namespace label;
using namespace label::test;

namespace
{
    double timeOfBeat (te::Edit& edit, double beat)
    {
        return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
    }

    /** A vocal track with one MIDI clip from 0 s, its notes [start beat, length, pitch, lyric]. */
    struct VocalLine
    {
        std::unique_ptr<Project> song;
        te::AudioTrack* track = nullptr;
        te::MidiClip* clip = nullptr;
    };

    VocalLine makeVocalLine (std::initializer_list<std::tuple<double, double, int, const char*>> notes)
    {
        VocalLine v;
        v.song = Project::createUntitled (engine());
        auto& edit = v.song->getEdit();
        v.track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
        REQUIRE (v.track != nullptr);
        instruments::setKind (*v.track, "vocal");
        v.track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
        REQUIRE (vocals::pluginOf (*v.track) != nullptr);
        vocals::pluginOf (*v.track)->setVoiceFolder (sharedTestVoicebank(), nullptr);

        v.clip = v.track->insertMIDIClip ("Line", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (8.0) }, nullptr).get();
        REQUIRE (v.clip != nullptr);

        for (const auto& [start, length, pitch, lyric] : notes)
        {
            auto* note = v.clip->getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (start), tracktion::BeatDuration::fromBeats (length), 100, 0, nullptr);
            REQUIRE (note != nullptr);
            vocals::setLyric (*note, juce::String::fromUTF8 (lyric), nullptr);
        }

        return v;
    }
}

TEST_CASE ("tempo map: changes are added, moved, retimed and removed; the start stays")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();

    CHECK (tempo::changesOf (edit) == std::vector<tempo::Change> { { 0.0, 120.0 } });

    // 120 bpm, then 60 from beat 4: beat 4 is at 2 s, beat 8 at 2 + 4 s.
    CHECK (tempo::add (edit, 4.0, 60.0).isEmpty());
    CHECK (tempo::changesOf (edit) == std::vector<tempo::Change> { { 0.0, 120.0 }, { 4.0, 60.0 } });
    CHECK (timeOfBeat (edit, 8.0) == doctest::Approx (6.0));
    CHECK ((double) tempo::describe (edit)[1]["time"] == doctest::Approx (2.0));

    SUBCASE ("refused: on top of another, at the start, out of range")
    {
        CHECK (tempo::add (edit, 4.0, 90.0).isNotEmpty());
        CHECK (tempo::add (edit, 4.01, 90.0).isNotEmpty());
        CHECK (tempo::add (edit, 0.0, 90.0).isNotEmpty());
        CHECK (tempo::add (edit, 6.0, 10.0).isNotEmpty());
        CHECK (tempo::move (edit, 0, 2.0).isNotEmpty());
        CHECK (tempo::move (edit, 1, 0.0).isNotEmpty());
        CHECK (tempo::remove (edit, 0).isNotEmpty());
        CHECK (tempo::setBpm (edit, 5, 90.0).isNotEmpty());
        CHECK (tempo::changesOf (edit).size() == 2);
    }

    SUBCASE ("moved and retimed")
    {
        CHECK (tempo::move (edit, 1, 6.0).isEmpty());
        CHECK (timeOfBeat (edit, 6.0) == doctest::Approx (3.0));
        CHECK (tempo::setBpm (edit, 1, 240.0).isEmpty());
        CHECK (timeOfBeat (edit, 8.0) == doctest::Approx (3.5)); // 3 s, then 2 beats at 0.25 s

        // A move stays between its neighbours.
        CHECK (tempo::add (edit, 10.0, 90.0).isEmpty());
        CHECK (tempo::move (edit, 1, 12.0).isNotEmpty());
    }

    SUBCASE ("removed")
    {
        CHECK (tempo::remove (edit, 1).isEmpty());
        CHECK (tempo::changesOf (edit).size() == 1);
        CHECK (timeOfBeat (edit, 8.0) == doctest::Approx (4.0));
    }
}

TEST_CASE ("tempo map: clips and vocal notes keep their beats when the tempo changes")
{
    auto v = makeVocalLine ({ { 3.0, 2.0, 69, "さ" } });
    auto& edit = v.song->getEdit();

    // Another clip at beat 8 (4 s at 120 bpm).
    auto later = v.track->insertMIDIClip ("Later", { tracktion::TimePosition::fromSeconds (4.0), tracktion::TimePosition::fromSeconds (5.0) }, nullptr);
    REQUIRE (later != nullptr);

    CHECK (tempo::add (edit, 4.0, 60.0).isEmpty());

    // The later clip is still at beat 8: 2 s at 120, then 4 beats at 60.
    CHECK (later->getPosition().getStart().inSeconds() == doctest::Approx (6.0));

    // The note across the change: beat 3 (1.5 s) to beat 5 (2 s + 1 beat at 60 = 3 s).
    const auto notes = vocals::notesOf (*v.track);
    REQUIRE (notes.size() == 1);
    CHECK (notes[0].start == doctest::Approx (1.5));
    CHECK (notes[0].end == doctest::Approx (3.0));
}

TEST_CASE ("tempo map: the loop range and a placed end stay on their bars when the tempo changes")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    const auto beats = [&] (double seconds) { return edit.tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (seconds)).inBeats(); };
    const auto check = [&]
    {
        const auto range = songend::rangeOf (edit);
        REQUIRE (range.has_value());
        CHECK (beats (range->getStart()) == doctest::Approx (32.0));
        CHECK (beats (range->getEnd()) == doctest::Approx (64.0));
        CHECK (beats (songend::manualEnd (edit).value_or (0.0)) == doctest::Approx (80.0));
        CHECK (edit.getTransport().getLoopRange().getStart().inSeconds() == doctest::Approx (range->getStart()));
    };

    // Bars 9 to 17 at 120 bpm, the end at bar 21.
    songend::setLooping (edit, true);
    songend::setRange (edit, juce::Range<double> (16.0, 32.0));
    songend::setManualEnd (edit, 40.0, nullptr);
    songend::sync (edit);
    um.clearUndoHistory();
    um.beginNewTransaction();

    REQUIRE (tempo::setBpm (edit, 0, 100.0).isEmpty());
    CHECK (songend::rangeOf (edit)->getStart() == doctest::Approx (19.2));
    check();

    // One undo takes the tempo and the range back together.
    REQUIRE (um.undo());
    songend::sync (edit);
    CHECK (songend::rangeOf (edit)->getStart() == doctest::Approx (16.0));
    CHECK (songend::manualEnd (edit).value_or (0.0) == doctest::Approx (40.0));
    check();

    REQUIRE (tempo::add (edit, 8.0, 60.0).isEmpty());
    check();
    REQUIRE (tempo::move (edit, 1, 40.0).isEmpty()); // inside the range
    check();
    REQUIRE (tempo::setRamp (edit, 0, true).isEmpty());
    check();
    REQUIRE (tempo::remove (edit, 1).isEmpty());
    check();

    // No range and an end that follows the clips: neither appears.
    songend::setRange (edit, std::nullopt);
    songend::setManualEnd (edit, std::nullopt, nullptr);
    REQUIRE (tempo::setBpm (edit, 0, 90.0).isEmpty());
    CHECK_FALSE (songend::rangeOf (edit).has_value());
    CHECK_FALSE (songend::manualEnd (edit).has_value());
}

TEST_CASE ("tempo map: saved and opened; a version 7 song's one tempo becomes the map")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    CHECK (tempo::setBpm (edit, 0, 96.0).isEmpty());
    CHECK (tempo::add (edit, 8.0, 132.0).isEmpty());
    CHECK (tempo::add (edit, 16.5, 72.0).isEmpty());

    const auto json = format::write (edit, temp.dir);
    CHECK ((int) json["version"] >= 8); // the tempo map arrived in version 8
    REQUIRE (json["tempo"]["changes"].size() == 3);
    CHECK ((double) json["tempo"]["changes"][2]["beat"] == doctest::Approx (16.5));
    CHECK_FALSE (json["tempo"].hasProperty ("bpm"));

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), temp.dir, warnings).wasOk());
    CHECK (tempo::changesOf (reopened->getEdit()) == tempo::changesOf (edit));

    // Version 7: "tempo": { "bpm" }.
    juce::DynamicObject::Ptr tempoV7 = new juce::DynamicObject();
    tempoV7->setProperty ("bpm", 97.5);
    tempoV7->setProperty ("timeSignature", juce::Array<juce::var> { 3, 4 });
    juce::DynamicObject::Ptr v7 = new juce::DynamicObject();
    v7->setProperty ("format", format::formatName);
    v7->setProperty ("version", 7);
    v7->setProperty ("tempo", juce::var (tempoV7.get()));
    v7->setProperty ("tracks", juce::Array<juce::var>());

    auto old = Project::createUntitled (engine());
    REQUIRE (format::read (juce::var (v7.get()), old->getEdit(), temp.dir, warnings).wasOk());
    CHECK (tempo::changesOf (old->getEdit()) == std::vector<tempo::Change> { { 0.0, 97.5 } });
    CHECK (old->getEdit().tempoSequence.getTimeSig (0)->numerator.get() == 3);
}

TEST_CASE ("tempo map golden audio: a vocal phrase sung across a tempo change")
{
    // さ く ら: ら holds two beats across a change at beat 2 (120 -> 80 bpm): from 1 s to 2.5 s.
    auto v = makeVocalLine ({ { 0.0, 1.0, 69, "さ" }, { 1.0, 1.0, 71, "く" }, { 2.0, 2.0, 72, "ら" } });
    CHECK (tempo::add (v.song->getEdit(), 2.0, 80.0).isEmpty());

    const auto notes = vocals::notesOf (*v.track);
    REQUIRE (notes.size() == 3);
    CHECK (notes[2].start == doctest::Approx (1.0));
    CHECK (notes[2].end == doctest::Approx (2.5));

    juce::String error;
    const auto bank = vocal::Voicebank::load (sharedTestVoicebank(), error);
    REQUIRE_MESSAGE (bank != nullptr, error);
    vocal::AnalysisCache cache;
    juce::StringArray missing;
    const auto phrases = vocal::splitPhrases (notes);
    REQUIRE (phrases.size() == 1);
    const auto r = vocal::renderPhrase (*bank, phrases.front(), cache, missing);
    REQUIRE (r.audio.getNumSamples() > 0);

    // If this fails after an intended change, listen to both files, then update the reference
    // with LABEL_UPDATE_GOLDEN=1 and commit it.
    const auto golden = juce::File (LABEL_GOLDEN_DIR).getChildFile ("tempo-change.wav");

    if (juce::SystemStats::getEnvironmentVariable ("LABEL_UPDATE_GOLDEN", {}).isNotEmpty() || ! golden.existsAsFile())
    {
        golden.getParentDirectory().createDirectory();
        golden.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (golden.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (vocal::voiceSampleRate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (r.audio, 0, r.audio.getNumSamples());
        writer.reset();
        FAIL_CHECK ("Wrote a new golden file (" << golden.getFullPathName() << "): listen to it, then commit it.");
        return;
    }

    const auto reference = readAudio (golden);
    REQUIRE (reference.getNumSamples() == r.audio.getNumSamples());

    double signal = 0, difference = 0;
    for (int i = 0; i < reference.getNumSamples(); ++i)
    {
        const auto s = (double) reference.getSample (0, i);
        const auto d = s - r.audio.getSample (0, i);
        signal += s * s;
        difference += d * d;
    }

    CHECK (10.0 * std::log10 (signal / std::max (difference, 1e-30)) > 50.0);
}

//==============================================================================
// Time-signature changes (arranging step 2).

namespace
{
    std::vector<std::pair<int, int>> barsAndNumerators (te::Edit& edit)
    {
        std::vector<std::pair<int, int>> out;
        const auto described = tempo::describeMeters (edit); // kept: the list lives inside it
        if (auto* list = described.getArray())
            for (const auto& m : *list)
                out.emplace_back ((int) m["bar"], (int) m["numerator"]);
        return out;
    }
}

TEST_CASE ("time signatures: changes at bars, later ones keep their bars, nothing moves in time")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    CHECK (tempo::metersOf (edit) == std::vector<tempo::Meter> { { 0.0, 4 } });

    // A MIDI clip with a note at beat 20: it must stay where it plays, whatever the bars do.
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto clip = track->insertMIDIClip ("Line", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (20.0) }, nullptr);
    clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (20.0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    const auto noteTime = [&] { return clip->getTimeOfContentBeat (tracktion::BeatPosition::fromBeats (20.0)).inSeconds(); };
    const auto before = noteTime();

    // 3/4 from bar 3 (beat 8), 5/4 from bar 6 (8 + 3 * 3 = beat 17).
    CHECK (tempo::addMeter (edit, 3, 3).isEmpty());
    CHECK (tempo::addMeter (edit, 6, 5).isEmpty());
    CHECK (tempo::metersOf (edit) == std::vector<tempo::Meter> { { 0.0, 4 }, { 8.0, 3 }, { 17.0, 5 } });
    CHECK (barsAndNumerators (edit) == std::vector<std::pair<int, int>> { { 1, 4 }, { 3, 3 }, { 6, 5 } });
    CHECK (tempo::beatOfBar (edit, 4) == doctest::Approx (11.0));
    CHECK (tempo::beatOfBar (edit, 7) == doctest::Approx (22.0));
    CHECK (noteTime() == doctest::Approx (before));

    // Tracktion counts bars the same way (the ruler, MIDI export and recording use it).
    const auto barsAt = [&] (double beat) { return edit.tempoSequence.toBarsAndBeats (edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat))); };
    CHECK (barsAt (11.0).bars == 3); // bar 4 (0-based 3)
    CHECK (barsAt (11.0).numerator == 3);
    CHECK (barsAt (22.0).bars == 6);
    CHECK (barsAt (22.0).numerator == 5);

    // The 3/4 becomes 2/4: the 5/4 stays at bar 6 (now beat 8 + 3 * 2 = 14).
    CHECK (tempo::setMeter (edit, 1, 2, 4).isEmpty());
    CHECK (tempo::metersOf (edit) == std::vector<tempo::Meter> { { 0.0, 4 }, { 8.0, 2 }, { 14.0, 5 } });

    // Moved to bar 4, removed; refusals change nothing.
    CHECK (tempo::moveMeter (edit, 1, 4).isEmpty());
    CHECK (barsAndNumerators (edit) == std::vector<std::pair<int, int>> { { 1, 4 }, { 4, 2 }, { 6, 5 } });
    CHECK (tempo::addMeter (edit, 4, 7).isNotEmpty());         // already one at bar 4
    CHECK (tempo::addMeter (edit, 1, 3).isNotEmpty());         // bar 1 is the song's own
    CHECK (tempo::addMeter (edit, 9, 0).isNotEmpty());         // no beats
    CHECK (tempo::setMeter (edit, 1, 3, 8).isNotEmpty());      // a change keeps the song's beat
    CHECK (tempo::moveMeter (edit, 0, 3).isNotEmpty());
    CHECK (tempo::removeMeter (edit, 0).isNotEmpty());
    CHECK (barsAndNumerators (edit) == std::vector<std::pair<int, int>> { { 1, 4 }, { 4, 2 }, { 6, 5 } });

    CHECK (tempo::removeMeter (edit, 1).isEmpty());
    CHECK (barsAndNumerators (edit) == std::vector<std::pair<int, int>> { { 1, 4 }, { 6, 5 } });
    CHECK (noteTime() == doctest::Approx (before));

    // Undo, one step per edit.
    auto& um = edit.getUndoManager();
    um.beginNewTransaction();
    CHECK (tempo::addMeter (edit, 8, 7).isEmpty());
    CHECK (tempo::metersOf (edit).size() == 3);
    um.undo();
    CHECK (barsAndNumerators (edit) == std::vector<std::pair<int, int>> { { 1, 4 }, { 6, 5 } });
}

TEST_CASE ("time signatures: saved and opened; older songs and bad files")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    CHECK (tempo::setMeter (edit, 0, 6, 8).isEmpty());
    CHECK (tempo::addMeter (edit, 5, 9).isEmpty());   // 9/8 from bar 5 (beat 24)
    CHECK (tempo::add (edit, 30.0, 140.0).isEmpty()); // and a tempo change after it

    const auto json = format::write (edit, temp.dir);
    CHECK ((int) json["version"] == format::currentVersion);
    CHECK (json["tempo"]["timeSignature"][0] == juce::var (6));
    CHECK (json["tempo"]["timeSignature"][1] == juce::var (8));
    REQUIRE (json["tempo"]["meters"].size() == 1);
    CHECK ((double) json["tempo"]["meters"][0]["beat"] == doctest::Approx (24.0));

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), temp.dir, warnings).wasOk());
    CHECK (tempo::metersOf (reopened->getEdit()) == tempo::metersOf (edit));
    CHECK (tempo::denominatorOf (reopened->getEdit()) == 8);
    CHECK (tempo::changesOf (reopened->getEdit()) == tempo::changesOf (edit));

    // A change off a bar line (beat 25 in 6/8 bars), or with no beats, is dropped on opening.
    auto bad = json;
    juce::Array<juce::var> meters;
    for (auto [beat, numerator] : { std::pair { 25.0, 3 }, std::pair { 36.0, 0 }, std::pair { 36.0, 5 } })
    {
        juce::DynamicObject::Ptr m = new juce::DynamicObject();
        m->setProperty ("beat", beat);
        m->setProperty ("numerator", numerator);
        meters.add (juce::var (m.get()));
    }
    bad["tempo"].getDynamicObject()->setProperty ("meters", meters);
    auto lenient = Project::createUntitled (engine());
    REQUIRE (format::read (bad, lenient->getEdit(), temp.dir, warnings).wasOk());
    CHECK (tempo::metersOf (lenient->getEdit()) == std::vector<tempo::Meter> { { 0.0, 6 }, { 36.0, 5 } });

    // A version 9 song (no "meters") opens with its one signature.
    juce::DynamicObject::Ptr v9 = new juce::DynamicObject();
    v9->setProperty ("format", format::formatName);
    v9->setProperty ("version", 9);
    juce::DynamicObject::Ptr t9 = new juce::DynamicObject();
    t9->setProperty ("timeSignature", juce::Array<juce::var> { 3, 4 });
    v9->setProperty ("tempo", juce::var (t9.get()));
    v9->setProperty ("tracks", juce::Array<juce::var>());
    auto old = Project::createUntitled (engine());
    REQUIRE (format::read (juce::var (v9.get()), old->getEdit(), temp.dir, warnings).wasOk());
    CHECK (tempo::metersOf (old->getEdit()) == std::vector<tempo::Meter> { { 0.0, 3 } });
}

TEST_CASE ("tempo map: a change glides to the next one's tempo")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    REQUIRE (tempo::add (edit, 12.0, 60.0).isEmpty());
    CHECK (timeOfBeat (edit, 12.0) == doctest::Approx (6.0));

    // Something at beat 12, which stays there.
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    auto clip = track->insertMIDIClip ("After", { tracktion::TimePosition::fromSeconds (6.0), tracktion::TimePosition::fromSeconds (8.0) }, nullptr);
    REQUIRE (clip != nullptr);

    CHECK (tempo::setRamp (edit, 1, true).isNotEmpty());    // nothing after it
    CHECK (tempo::setRamp (edit, 2, true).isNotEmpty());
    edit.getUndoManager().beginNewTransaction();
    CHECK (tempo::setRamp (edit, 0, true).isEmpty());

    const auto glide = std::vector<tempo::Change> { { 0.0, 120.0, true }, { 12.0, 60.0 } };
    CHECK (tempo::changesOf (edit) == glide);

    // 120 to 60 evenly over 12 beats takes 12 ln 2 = 8.32 s (the steps come within a hundredth).
    const auto end = timeOfBeat (edit, 12.0);
    CHECK (end == doctest::Approx (12.0 * std::log (2.0)).epsilon (0.01));
    CHECK (clip->getPosition().getStart().inSeconds() == doctest::Approx (end));
    CHECK (tempo::bpmAt (glide, 6.0) == doctest::Approx (90.0));
    CHECK (tempo::bpmAt (glide, 20.0) == doctest::Approx (60.0));

    SUBCASE ("its steps are the ones played, in what the UI is sent too")
    {
        const auto steps = tempo::stepsOf (edit);
        REQUIRE (steps.size() == 49); // four a beat, then 60
        CHECK (steps.back().bpm == doctest::Approx (60.0));

        double time = 0;
        for (size_t i = 0; i < steps.size(); ++i)
        {
            CHECK (steps[i].time == doctest::Approx (time));
            CHECK (steps[i].beat == doctest::Approx (0.25 * (double) i));
            if (i + 1 < steps.size())
                time += (steps[i + 1].beat - steps[i].beat) * 60.0 / steps[i].bpm;
        }

        const auto described = tempo::describe (edit);
        REQUIRE (described.size() == 2);
        CHECK ((bool) described[0]["ramp"]);
        CHECK (described[0]["steps"].size() == 47);
        CHECK ((double) described[1]["time"] == doctest::Approx (end));
        CHECK_FALSE (described[1].hasProperty ("ramp"));
    }

    SUBCASE ("a change added part way carries it on, one with its own tempo bends it")
    {
        CHECK (tempo::add (edit, 6.0, 90.0).isEmpty());
        CHECK (tempo::changesOf (edit) == std::vector<tempo::Change> { { 0.0, 120.0, true }, { 6.0, 90.0, true }, { 12.0, 60.0 } });
        CHECK (timeOfBeat (edit, 12.0) == doctest::Approx (end).epsilon (0.001));
        CHECK (clip->getPosition().getStart().inSeconds() == doctest::Approx (timeOfBeat (edit, 12.0)));
    }

    SUBCASE ("with a time signature change inside it")
    {
        CHECK (tempo::addMeter (edit, 2, 3).isEmpty());
        const auto steps = tempo::stepsOf (edit);
        for (size_t i = 0; i < steps.size(); ++i)
        {
            const auto time = timeOfBeat (edit, steps[i].beat);
            CHECK (steps[i].time == doctest::Approx (time));
        }
        CHECK (steps.back().beat == doctest::Approx (12.0));
    }

    SUBCASE ("the change it leads to removed: the tempo holds, now and when another is added")
    {
        CHECK (tempo::remove (edit, 1).isEmpty());
        CHECK (tempo::changesOf (edit) == std::vector<tempo::Change> { { 0.0, 120.0 } });
        CHECK (clip->getPosition().getStart().inSeconds() == doctest::Approx (6.0));
        CHECK (tempo::add (edit, 8.0, 60.0).isEmpty());
        CHECK (timeOfBeat (edit, 8.0) == doctest::Approx (4.0));
    }

    SUBCASE ("stopped, and undone")
    {
        edit.getUndoManager().undo();
        CHECK (timeOfBeat (edit, 12.0) == doctest::Approx (6.0));
        CHECK (clip->getPosition().getStart().inSeconds() == doctest::Approx (6.0));
        edit.getUndoManager().redo();
        CHECK (clip->getPosition().getStart().inSeconds() == doctest::Approx (end));
        CHECK (tempo::setRamp (edit, 0, false).isEmpty());
        CHECK (clip->getPosition().getStart().inSeconds() == doctest::Approx (6.0));
    }

    SUBCASE ("saved and opened")
    {
        TempFolder temp;
        const auto json = format::write (edit, temp.dir);
        CHECK ((bool) json["tempo"]["changes"][0]["ramp"]);
        CHECK_FALSE (json["tempo"]["changes"][1].hasProperty ("ramp"));

        auto reopened = Project::createUntitled (engine());
        juce::StringArray warnings;
        REQUIRE (format::read (json, reopened->getEdit(), temp.dir, warnings).wasOk());
        CHECK (tempo::changesOf (reopened->getEdit()) == glide);
        CHECK (timeOfBeat (reopened->getEdit(), 12.0) == doctest::Approx (end));
    }
}
