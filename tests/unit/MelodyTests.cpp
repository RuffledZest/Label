// A tune in a recording as notes (daw/Melody): the keys they land on, and where they go in the song
// when the clip is trimmed, sped up, repeated or pitched. Finding the notes: AudioPitchTests.
#include "TestHelpers.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Melody.h"
#include "daw/PitchEdits.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    using Notes = std::vector<audiopitch::Note>;

    juce::String keysOf (const Notes& notes)
    {
        juce::StringArray out;
        for (const auto& n : notes)
            out.add (juce::String (juce::roundToInt (n.pitch)));
        return out.joinIntoString (" ");
    }

    /** A 4 s recording on a track at 1 s, and three notes "found" in it. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> project = Project::createUntitled (engine());
        te::Edit& edit = project->getEdit();
        te::WaveAudioClip* clip = nullptr;
        const Notes found { { 0.5, 0.4, 57.0 }, { 1.0, 0.5, 60.0 }, { 3.0, 0.5, 64.0 } };

        Song()
        {
            juce::StringArray errors;
            const auto clips = project->importAudio ({ writeSine (temp.dir.getChildFile ("Hum.wav"), 4.0, 220.0, 0.3f) }, nullptr, tracktion::TimePosition::fromSeconds (1.0), errors);
            REQUIRE (clips.size() == 1);
            clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (edit)[0]->getClips()[0]);
            REQUIRE (clip != nullptr);
            CHECK (melody::problemWith (*clip).isEmpty());
        }

        /** "57@1.5+0.4": each note, when it starts in the song and for how long, in seconds. */
        juce::String written()
        {
            edit.getUndoManager().beginNewTransaction();
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            auto* midi = melody::write (*clip, melody::onKeys (melody::heardIn (*clip, found)), *track);
            REQUIRE (midi != nullptr);
            CHECK (clip->isMuted());
            juce::StringArray out;
            for (auto* n : midi->getSequence().getNotes())
            {
                const auto range = n->getEditTimeRange (*midi);
                out.add (juce::String (n->getNoteNumber()) + "@" + juce::String (std::round (range.getStart().inSeconds() * 100.0) / 100.0)
                         + "+" + juce::String (std::round (range.getLength().inSeconds() * 100.0) / 100.0));
            }
            return out.joinIntoString (" ");
        }
    };
}

TEST_CASE ("melody: notes land on keys by how they sit to each other, not to concert pitch")
{
    // Everything 40 to 60 cents flat: rounded one by one, half of them would be a key too low.
    const Notes flat { { 0, 0.5, 59.6 }, { 0.5, 0.5, 61.4 }, { 1, 0.5, 63.55 }, { 1.5, 0.5, 64.45 }, { 2, 0.5, 66.5 } };
    CHECK (std::abs (std::abs (melody::tuningOf (flat)) - 0.5) < 0.05);
    const auto keys = melody::onKeys (flat);
    REQUIRE (keys.size() == 5);
    CHECK (keys[1].pitch - keys[0].pitch == 2);
    CHECK (keys[2].pitch - keys[0].pitch == 4);
    CHECK (keys[3].pitch - keys[0].pitch == 5);
    CHECK (keys[4].pitch - keys[0].pitch == 7);

    CHECK (melody::tuningOf ({ { 0, 1, 60.2 }, { 1, 1, 62.2 } }) == doctest::Approx (0.2));
    CHECK (melody::tuningOf ({ { 0, 1, 59.8 }, { 1, 1, 62.0 } }) == doctest::Approx (-0.1));
    CHECK (melody::tuningOf ({ { 0, 1, 60.0 }, { 1, 1, 62.5 } }) == 0.0); // they don't agree
    CHECK (melody::tuningOf ({}) == 0.0);
}

TEST_CASE ("melody: a note that slid is one note; the same key sung twice is two")
{
    CHECK (keysOf (melody::onKeys ({ { 0, 0.3, 59.7 }, { 0.3, 0.5, 60.3 }, { 0.9, 0.5, 60.0 }, { 1.4, 0.5, 62.0 } })) == "60 60 62");
    const auto one = melody::onKeys ({ { 0, 0.3, 59.7 }, { 0.3, 0.5, 60.3 } });
    REQUIRE (one.size() == 1);
    CHECK (one[0].length == doctest::Approx (0.8));
}

TEST_CASE ("melody: notes go where the clip plays them")
{
    Song s;
    SUBCASE ("as it is")
    {
        CHECK (s.written() == "57@1.5+0.4 60@2+0.5 64@4+0.5");
        REQUIRE (s.edit.getUndoManager().undo());
        CHECK_FALSE (s.clip->isMuted());
        CHECK (te::getAudioTracks (s.edit).size() == 1);
    }
    SUBCASE ("trimmed: a note cut into is kept as far as it's heard")
    {
        s.clip->setStart (tracktion::TimePosition::fromSeconds (2.25), true, false);
        s.clip->setEnd (tracktion::TimePosition::fromSeconds (4.02), true);
        CHECK (s.written() == "60@2.25+0.25"); // 0.02 s of the last note isn't one
    }
    SUBCASE ("twice as fast")
    {
        clipstretch::setSpeed (*s.clip, 2.0);
        CHECK (s.written() == "57@1.25+0.2 60@1.5+0.25 64@2.5+0.25");
    }
    SUBCASE ("pitched up, one note corrected")
    {
        pitchedits::setEdits (*s.clip, { { 1.0, 1.5, 1.0 } }, nullptr);
        clipstretch::setPitch (*s.clip, 2.0);
        CHECK (s.written() == "59@1.5+0.4 63@2+0.5 66@4+0.5");
    }
    SUBCASE ("following a tempo that changed")
    {
        REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
        s.edit.tempoSequence.getTempo (0)->setBpm (60.0);
        CHECK (s.written() == "57@3+0.8 60@4+1 64@8+1");
    }
}

TEST_CASE ("melody: hummed as people do: flat, with vibrato, scooping into notes and drifting down")
{
    // The pitch curve of a tune (seconds per note; 0 = a breath) as the tracker gives it.
    const std::vector<std::pair<int, double>> tune { { 60, 0.4 }, { 60, 0.4 }, { 67, 0.4 }, { 67, 0.4 }, { 69, 0.4 }, { 69, 0.4 }, { 67, 0.8 }, { 0, 0.3 },
                                                     { 65, 0.4 }, { 65, 0.4 }, { 64, 0.4 }, { 64, 0.4 }, { 62, 0.4 }, { 62, 0.4 }, { 60, 0.9 } };
    std::vector<float> hz;
    juce::Random random (7);
    for (const auto& [key, seconds] : tune)
    {
        const auto frames = juce::roundToInt (seconds / audiopitch::framePeriod);
        const auto off = key == 0 ? 0.0 : random.nextDouble() * 0.2 - 0.1; // each note a little off
        for (int i = 0; i < frames; ++i)
        {
            const auto t = i * audiopitch::framePeriod;
            const auto song = (double) hz.size() * audiopitch::framePeriod;
            // "da da": 50 ms without a pitch between notes.
            if (key == 0 || seconds - t < 0.05)
            {
                hz.push_back (0.0f);
                continue;
            }
            const auto scoop = -1.5 * std::exp (-t / 0.03);
            const auto vibrato = t > 0.2 ? 0.35 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t) : 0.0;
            const auto pitch = key - 0.35 - 0.02 * song + off + scoop + vibrato;
            hz.push_back ((float) (440.0 * std::pow (2.0, (pitch - 69.0) / 12.0)));
        }
    }
    CHECK (keysOf (melody::onKeys (audiopitch::notesOf (hz))) == "60 60 67 67 69 69 67 65 65 64 64 62 62 60");
}
