// Joining clips (engine/daw/ClipJoin) and muting them: a joined clip plays what its pieces played,
// a split joined again is what it was, and what can't be one clip is refused with nothing changed.
#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/ClipJoin.h"
#include "daw/Controllers.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/MidiTakes.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Takes.h"
#include "daw/Vocals.h"

using namespace label;
using namespace label::test;

namespace
{
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Edit& edit = song->getEdit();
        te::AudioTrack* track = nullptr;

        explicit Song (const char* kind)
        {
            track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            instruments::setKind (*track, kind);
        }

        te::MidiClip* midi (double start, double length)
        {
            const auto from = tracktion::TimePosition::fromSeconds (start);
            auto clip = track->insertMIDIClip ("Part", { from, from + tracktion::TimeDuration::fromSeconds (length) }, nullptr);
            REQUIRE (clip != nullptr);
            return clip.get();
        }

        te::WaveAudioClip* audio (const juce::File& file, double start, double length, double offset = 0)
        {
            const auto from = tracktion::TimePosition::fromSeconds (start);
            auto clip = track->insertWaveClip ("Sound", file, { { from, from + tracktion::TimeDuration::fromSeconds (length) }, tracktion::TimeDuration::fromSeconds (offset) }, false);
            REQUIRE (clip != nullptr);
            return clip.get();
        }

        te::Clip* split (te::Clip& clip, double at)
        {
            auto* right = track->splitClip (clip, tracktion::TimePosition::fromSeconds (at));
            REQUIRE (right != nullptr);
            return right;
        }

        juce::AudioBuffer<float> render (const char* name)
        {
            Exporter::Settings settings;
            settings.bitDepth = 32; // no dither
            Exporter exporter;
            bool done = false;
            juce::File written;
            exporter.start (edit, settings, temp.dir.getChildFile (name), [] (float) {}, [&] (juce::Result r, juce::File f)
            {
                CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
                written = f;
                done = true;
            });
            REQUIRE (waitFor ([&] { return done; }, 60000));
            return readAudio (written);
        }
    };

    void add (te::MidiClip& clip, int pitch, double start, double length)
    {
        clip.getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (start), tracktion::BeatDuration::fromBeats (length), 100, 0, nullptr);
    }

    /** "60@0+1 64@2+0.5": pitch, start and length in beats, in time order. */
    juce::String notesOf (te::MidiClip& clip)
    {
        juce::StringArray out;
        for (auto* n : clip.getSequence().getNotes())
            out.add (juce::String (n->getNoteNumber()) + "@" + juce::String (juce::roundToInt (n->getStartBeat().inBeats() * 1000) / 1000.0)
                     + "+" + juce::String (juce::roundToInt (n->getLengthBeats().inBeats() * 1000) / 1000.0));
        return out.joinIntoString (" ");
    }
}

TEST_CASE ("join clips: a MIDI clip split and joined is what it was, a held note included")
{
    Song s ("instrument");
    auto* clip = s.midi (1.0, 4.0); // 8 beats at 120 bpm
    add (*clip, 60, 0.0, 1.0);
    add (*clip, 64, 3.0, 2.0); // across the split
    add (*clip, 67, 6.0, 1.0);
    REQUIRE (controllers::setLane (*clip, "cc1", juce::Array<juce::var> { 1.0, 40, 5.0, 90 }, nullptr).isEmpty());
    const auto before = notesOf (*clip);
    auto* right = s.split (*clip, 3.0);
    REQUIRE (s.track->getClips().size() == 2);

    auto& um = s.edit.getUndoManager();
    um.beginNewTransaction ("Join Clips");
    REQUIRE (clipjoin::problemWith ({ right, clip }).isEmpty()); // in any order
    auto* joined = clipjoin::join ({ right, clip }, &um);
    REQUIRE (joined == clip);
    CHECK (s.track->getClips().size() == 1);
    CHECK (joined->getPosition().getStart().inSeconds() == doctest::Approx (1.0));
    CHECK (joined->getPosition().getLength().inSeconds() == doctest::Approx (4.0));
    CHECK (notesOf (*clip) == before);
    const auto lane = controllers::toJson (*clip)["cc1"];
    REQUIRE (lane.size() == 6); // the value in effect where the second piece started is written out
    CHECK ((double) lane[0] == doctest::Approx (1.0));
    CHECK ((double) lane[2] == doctest::Approx (4.0));
    CHECK ((int) lane[3] == 40);
    CHECK ((int) lane[5] == 90);

    um.undo();
    CHECK (s.track->getClips().size() == 2);
    um.redo();
    CHECK (s.track->getClips().size() == 1);
    CHECK (notesOf (*dynamic_cast<te::MidiClip*> (s.track->getClips()[0])) == before);
}

TEST_CASE ("join clips: apart, trimmed and across a tempo change, the notes stay where they sounded")
{
    Song s ("instrument");
    s.edit.tempoSequence.insertTempo (tracktion::BeatPosition::fromBeats (4.0), 60.0, 1.0f); // 120, then 60 from 2 s
    auto* first = s.midi (0.0, 1.0);
    add (*first, 60, 0.0, 1.0);
    add (*first, 61, 1.5, 4.0);  // cut by the clip's end at beat 2
    add (*first, 62, 3.0, 1.0);  // outside the clip: never heard
    auto* second = s.midi (3.0, 2.0); // beats 5 to 7
    add (*second, 70, 0.5, 1.0);
    second->setPosition ({ { tracktion::TimePosition::fromSeconds (4.0), tracktion::TimePosition::fromSeconds (5.0) }, tracktion::TimeDuration::fromSeconds (1.0) });

    auto* joined = dynamic_cast<te::MidiClip*> (clipjoin::join ({ first, second }, nullptr));
    REQUIRE (joined != nullptr);
    CHECK (joined->getPosition().getEnd().inSeconds() == doctest::Approx (5.0));
    CHECK (notesOf (*joined) == "60@0+1 61@1.5+0.5 70@6+0.5"); // the last from the second clip's left edge
}

TEST_CASE ("join clips: vocal clips keep lyrics and curves; two voices are refused")
{
    Song s ("vocal");
    auto* clip = s.midi (0.0, 4.0);
    add (*clip, 60, 0.0, 3.0);
    add (*clip, 62, 4.0, 2.0);
    vocals::setLyric (*clip->getSequence().getNotes()[0], "la", nullptr);
    vocals::setLyric (*clip->getSequence().getNotes()[1], "do", nullptr);
    vocals::setCurve (*clip, vocal::Param::pitch, { { 1.0, 0.0f }, { 3.0, 100.0f }, { 5.0, 0.0f } }, nullptr);
    auto* right = dynamic_cast<te::MidiClip*> (s.split (*clip, 1.5)); // beat 3: on the curve's top

    SUBCASE ("joined")
    {
        auto* joined = dynamic_cast<te::MidiClip*> (clipjoin::join ({ clip, right }, nullptr));
        REQUIRE (joined != nullptr);
        CHECK (notesOf (*joined) == "60@0+3 62@4+2");
        CHECK (vocals::lyricOf (*joined->getSequence().getNotes()[0]) == "la");
        CHECK (vocals::lyricOf (*joined->getSequence().getNotes()[1]) == "do");
        vocal::Curve curve;
        for (const auto& [beat, value] : vocals::curveOf (*joined, vocal::Param::pitch))
            curve.points.emplace_back (beat, value);
        for (const auto& [beat, value] : { std::pair { 1.0, 0.0 }, { 2.0, 50.0 }, { 2.999, 99.95 }, { 3.0, 100.0 }, { 3.001, 99.95 }, { 4.0, 50.0 }, { 5.0, 0.0 } })
            CHECK (curve.valueAt (beat) == doctest::Approx (value).epsilon (0.01));
    }

    SUBCASE ("refused")
    {
        vocals::setVoicePath (*right, "C:/voices/Other", nullptr);
        CHECK (clipjoin::problemWith ({ clip, right }).contains ("different voices"));
        CHECK (clipjoin::join ({ clip, right }, nullptr) == nullptr);
        CHECK (s.track->getClips().size() == 2);
    }
}

TEST_CASE ("join clips: pieces of one recording become one clip that sounds the same")
{
    Song s ("audio");
    const auto file = writeSine (s.temp.dir.getChildFile ("Tone.wav"), 4.0);
    auto* clip = s.audio (file, 0.5, 3.0, 0.25);
    const auto before = s.render ("before.wav");
    auto* middle = s.split (*clip, 1.5);
    auto* right = s.split (*middle, 2.5);

    CHECK (clipjoin::problemWith ({ clip, right }).isNotEmpty()); // not next to each other
    auto* joined = clipjoin::join ({ clip, right, middle }, nullptr);
    REQUIRE (joined != nullptr);
    CHECK (s.track->getClips().size() == 1);
    const auto after = s.render ("after.wav");
    REQUIRE (after.getNumSamples() == before.getNumSamples());
    auto difference = 0.0f;
    for (int i = 0; i < before.getNumSamples(); ++i)
        difference = juce::jmax (difference, std::abs (before.getSample (0, i) - after.getSample (0, i)));
    CHECK (difference < 1.0e-5f);
}

TEST_CASE ("join clips: audio that isn't one recording, mixed kinds and one clip are refused")
{
    Song s ("audio");
    const auto file = writeSine (s.temp.dir.getChildFile ("Tone.wav"), 4.0);
    auto* a = s.audio (file, 0.0, 1.0);
    auto* b = s.audio (writeSine (s.temp.dir.getChildFile ("Other.wav"), 4.0), 1.0, 1.0, 1.0);
    auto* c = s.audio (file, 2.0, 1.0, 1.0);
    CHECK (clipjoin::problemWith ({ a }).isNotEmpty());
    CHECK (clipjoin::problemWith ({ a, b }).contains ("one recording")); // another file
    CHECK (clipjoin::problemWith ({ a, c }).contains ("one recording")); // a gap
    c->setStart (tracktion::TimePosition::fromSeconds (1.0), false, true);
    CHECK (clipjoin::problemWith ({ a, c }).isEmpty());
    c->setGainDB (-6.0f);
    CHECK (clipjoin::problemWith ({ a, c }).isNotEmpty());
    auto* m = s.midi (5.0, 1.0);
    CHECK (clipjoin::problemWith ({ a, m }).contains ("Audio and MIDI"));
}

TEST_CASE ("a muted clip is silent, undoes, and stays muted when the song is saved and opened")
{
    Song s ("audio");
    auto* quiet = s.audio (writeSine (s.temp.dir.getChildFile ("Tone.wav"), 1.0), 0.0, 1.0);
    s.audio (writeSine (s.temp.dir.getChildFile ("Tone2.wav"), 1.0), 1.0, 1.0);
    auto& um = s.edit.getUndoManager();
    um.beginNewTransaction ("Mute Clip");
    clipedits::setMuted (*quiet, true, &um);
    CHECK (quiet->isMuted());

    const auto out = s.render ("muted.wav");
    CHECK (out.getMagnitude (0, 47000) < 1.0e-4f);
    CHECK (out.getMagnitude (50000, 40000) > 0.1f);

    const auto json = format::write (s.edit, s.temp.dir);
    auto copy = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, copy->getEdit(), s.temp.dir, warnings).wasOk());
    const auto clips = te::getAudioTracks (copy->getEdit())[0]->getClips();
    REQUIRE (clips.size() == 2);
    CHECK (clips[0]->isMuted());
    CHECK_FALSE (clips[1]->isMuted());

    um.undo();
    CHECK_FALSE (quiet->isMuted());
}

TEST_CASE ("join clips: a note edited after the split stays a note of its own, and hidden events come along")
{
    Song s ("vocal");
    auto* clip = s.midi (0.0, 4.0);
    add (*clip, 60, 1.0, 4.0);
    vocals::setLyric (*clip->getSequence().getNotes()[0], "la", nullptr);
    const auto pressure = te::MidiControllerEvent::channelPressureType;
    clip->getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (5.0), pressure, 90 << 7, nullptr);
    auto* right = dynamic_cast<te::MidiClip*> (s.split (*clip, 1.5)); // beat 3
    vocals::setLyric (*right->getSequence().getNotes()[0], "do", nullptr);

    auto* joined = dynamic_cast<te::MidiClip*> (clipjoin::join ({ clip, right }, nullptr));
    REQUIRE (joined != nullptr);
    CHECK (notesOf (*joined) == "60@1+2 60@3+2");
    CHECK (vocals::lyricOf (*joined->getSequence().getNotes()[1]) == "do");
    REQUIRE (joined->getSequence().getNumControllerEvents() == 1);
    CHECK (joined->getSequence().getControllerEvents()[0]->getType() == pressure);
    CHECK (joined->getSequence().getControllerEvents()[0]->getBeatPosition().inBeats() == doctest::Approx (5.0));
}

TEST_CASE ("join clips: takes, fades at the joint and overfull lanes are refused")
{
    Song s ("instrument");
    auto* a = s.midi (0.0, 1.0);
    auto* b = s.midi (1.0, 1.0);

    juce::Array<juce::var> dense;
    for (int i = 0; i < controllers::maxEvents / 2 + 10; ++i)
        dense.add (i * 1.0e-4, i % 100);
    REQUIRE (controllers::setLane (*a, "cc1", dense, nullptr).isEmpty());
    CHECK (clipjoin::problemWith ({ a, b }).isEmpty());
    REQUIRE (controllers::setLane (*b, "cc1", dense, nullptr).isEmpty());
    CHECK (clipjoin::problemWith ({ a, b }).contains ("more controller events"));
    controllers::setLane (*b, "cc1", juce::Array<juce::var>(), nullptr);

    miditakes::setTakes (*b, { miditakes::contentOf (b->getSequence(), false), miditakes::contentOf (b->getSequence(), false) }, 0, nullptr);
    REQUIRE (miditakes::count (*b) == 2);
    CHECK (clipjoin::problemWith ({ a, b }).contains ("takes"));

    Song t ("audio");
    auto* left = t.audio (writeSine (t.temp.dir.getChildFile ("Tone.wav"), 4.0), 0.0, 4.0);
    auto* right = dynamic_cast<te::WaveAudioClip*> (t.split (*left, 2.0));
    clipedits::afterSplit (*left, *right, nullptr);
    CHECK (clipjoin::problemWith ({ left, right }).isEmpty());
    clipedits::Fades fades;
    fades.out = 0.5;
    clipedits::setFades (*left, fades, nullptr);
    CHECK (clipjoin::problemWith ({ left, right }).contains ("fade"));
}

TEST_CASE ("a muted clip stays out of what happens around it")
{
    Song s ("audio");
    const auto at = [] (double t) { return tracktion::TimePosition::fromSeconds (t); };

    SUBCASE ("its neighbour doesn't crossfade into it")
    {
        auto* a = s.audio (writeSine (s.temp.dir.getChildFile ("A.wav"), 4.0), 0.0, 4.0);
        auto* b = s.audio (writeSine (s.temp.dir.getChildFile ("B.wav"), 4.0), 2.0, 4.0);
        clipedits::sync (*a, { true, true });
        CHECK (a->getAutoCrossfade());
        clipedits::setMuted (*b, true, nullptr);
        clipedits::sync (*a, { true, true });
        CHECK_FALSE (a->getAutoCrossfade());
        CHECK (a->getFadeOut().inSeconds() < 0.1);
    }

    SUBCASE ("recorded over, it becomes a take that doesn't play")
    {
        auto* old = s.audio (writeSine (s.song->getAudioFolder().getChildFile ("Old.wav"), 6.0), 0.0, 6.0);
        clipedits::setMuted (*old, true, nullptr);
        auto* fresh = s.audio (writeSine (s.song->getAudioFolder().getChildFile ("New.wav"), 2.0), 2.0, 2.0);
        const auto folder = takes::findFolder (s.edit, takes::addRecording (*s.track, *fresh, nullptr));
        REQUIRE (folder.has_value());
        CHECK (folder->takes.size() == 2);
        REQUIRE (folder->comp.size() == 3);
        CHECK (folder->comp[0].take == -1);
        CHECK (folder->comp[1].take == folder->takes[1].id);
        CHECK (folder->comp[2].take == -1);
    }

    SUBCASE ("MIDI recorded over it doesn't go into it")
    {
        Song m ("instrument");
        auto* old = m.midi (0.0, 4.0);
        juce::MidiMessageSequence played;
        played.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0.5);
        played.addEvent (juce::MidiMessage::noteOff (1, 60), 1.0);
        played.updateMatchedPairs();
        clipedits::setMuted (*old, true, nullptr);
        CHECK_FALSE (m.track->mergeInMidiSequence (played, at (0.0), nullptr, te::MidiList::NoteAutomationType::none));
        CHECK (old->getSequence().getNumNotes() == 0);
        clipedits::setMuted (*old, false, nullptr);
        CHECK (m.track->mergeInMidiSequence (played, at (0.0), nullptr, te::MidiList::NoteAutomationType::none));
        CHECK (old->getSequence().getNumNotes() == 1);
    }
}
