// The song's tempo map (engine/daw/Tempo; Vocal Pro step 6): editing it, content staying on its
// beats, saving and opening, and a vocal phrase sung across a tempo change.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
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
