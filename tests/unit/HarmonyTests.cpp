// Backing parts of a vocal track (daw/Harmony): the notes a part sings, the key it goes by, what a
// double changes, and that it's a track of its own that undoes in one step.
#include "TestHelpers.h"
#include "daw/Harmony.h"
#include "daw/Instruments.h"
#include "daw/MidiTakes.h"
#include "daw/Project.h"
#include "daw/SongKey.h"
#include "daw/Vocals.h"

using namespace label;
using namespace label::test;
using ai::music::Key;

namespace
{
    /** A vocal track singing some notes, one beat each, end to end. */
    struct Song
    {
        std::unique_ptr<Project> project = Project::createUntitled (engine());
        te::Edit& edit = project->getEdit();
        te::AudioTrack* lead = nullptr;

        explicit Song (std::initializer_list<int> pitches)
        {
            lead = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            lead->setName ("Lead");
            instruments::setKind (*lead, "vocal");
            lead->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
            auto* clip = add (*lead);
            double beat = 0;
            for (const auto pitch : pitches)
            {
                auto* note = clip->getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (beat), tracktion::BeatDuration::fromBeats (1), 100, 0, nullptr);
                vocals::setLyric (*note, "la", nullptr);
                beat += 1;
            }
            edit.getUndoManager().beginNewTransaction();
        }

        te::MidiClip* add (te::AudioTrack& track)
        {
            const auto range = edit.tempoSequence.toTime (tracktion::BeatRange (tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (16)));
            return track.insertMIDIClip ("Verse", range, nullptr).get();
        }

        te::AudioTrack* part (const char* id)
        {
            const auto key = harmony::keyFor (edit);
            REQUIRE (key.has_value());
            juce::String error;
            auto* track = harmony::add (*lead, *harmony::partNamed (id), key->key, error);
            REQUIRE_MESSAGE (track != nullptr, error);
            return track;
        }
    };

    te::MidiClip& clipOf (te::AudioTrack& track)
    {
        auto* clip = dynamic_cast<te::MidiClip*> (track.getClips()[0]);
        REQUIRE (clip != nullptr);
        return *clip;
    }

    juce::String sung (te::AudioTrack& track)
    {
        juce::StringArray out;
        for (auto* note : clipOf (track).getSequence().getNotes())
            out.add (juce::String (note->getNoteNumber()));
        return out.joinIntoString (" ");
    }
}

TEST_CASE ("harmony: a part's notes stay in the key")
{
    const Key cMajor { 0, false }, aMinor { 9, true };
    juce::StringArray thirds, sixths;
    for (const auto pitch : { 60, 62, 64, 65, 67, 69, 71, 72 })
    {
        thirds.add (juce::String (harmony::noteFor (pitch, 2, cMajor)));
        sixths.add (juce::String (harmony::noteFor (pitch, -5, cMajor)));
    }
    CHECK (thirds.joinIntoString (" ") == "64 65 67 69 71 72 74 76");
    CHECK (sixths.joinIntoString (" ") == "52 53 55 57 59 60 62 64"); // the thirds, an octave down
    CHECK (harmony::noteFor (69, 2, aMinor) == 72);
    CHECK (harmony::noteFor (69, -2, aMinor) == 65);

    // Notes outside the key: the third nearest the usual size.
    CHECK (harmony::noteFor (66, 2, cMajor) == 69);
    CHECK (harmony::noteFor (70, 2, cMajor) == 74);

    // Octaves keep the note whatever the key, and nothing leaves the keyboard.
    CHECK (harmony::noteFor (61, 7, cMajor) == 73);
    CHECK (harmony::noteFor (61, -7, cMajor) == 49);
    CHECK (harmony::noteFor (125, 7, cMajor) == 125);
    CHECK (harmony::noteFor (5, -7, cMajor) == 5);
}

TEST_CASE ("harmony: the song's key counts, else the one its notes are in")
{
    Song s { 60, 62, 64, 65, 67, 69, 71, 72, 67, 64, 60 };
    auto key = harmony::keyFor (s.edit);
    REQUIRE (key.has_value());
    CHECK (key->guessed);
    CHECK (key->key.name() == "C major");
    CHECK (sung (*s.part ("thirdAbove")).startsWith ("64 65 67"));

    songkey::setKey (s.edit, songkey::Key { 0, "Minor" }, nullptr);
    key = harmony::keyFor (s.edit);
    CHECK_FALSE (key->guessed);
    CHECK (sung (*s.part ("thirdAbove")).startsWith ("63 65 67"));

    // A pentatonic key has no thirds of its own: the scale it's part of.
    songkey::setKey (s.edit, songkey::Key { 9, "Minor pentatonic" }, nullptr);
    CHECK (harmony::keyFor (s.edit)->key.scale().size() == 7);
    CHECK (harmony::keyFor (s.edit)->key.name() == "A minor");
}

TEST_CASE ("harmony: a part is a quieter track of its own with the words, and one undo removes it")
{
    Song s { 60, 64, 67 };
    songkey::setKey (s.edit, songkey::Key { 0, "Major" }, nullptr);
    vocals::setCurve (clipOf (*s.lead), vocal::Param::pitch, { { 0.0, 10.0f }, { 1.0, 20.0f } }, nullptr);
    s.lead->getVolumePlugin()->setVolumeDb (-2.0f);
    s.edit.getUndoManager().beginNewTransaction();

    auto* low = s.part ("sixthBelow");
    auto* high = s.part ("thirdAbove");
    CHECK (sung (*s.lead) == "60 64 67");
    CHECK (sung (*high) == "64 67 71");
    CHECK (sung (*low) == "52 55 59");
    CHECK (high->getName() == "Lead Third Above");
    CHECK (vocals::isVocal (*high));
    CHECK (vocals::lyricOf (*clipOf (*high).getSequence().getNotes()[0]) == "la");
    CHECK (vocals::curveOf (clipOf (*high), vocal::Param::pitch) == vocals::curveOf (clipOf (*s.lead), vocal::Param::pitch));
    CHECK (high->getVolumePlugin()->getVolumeDb() == doctest::Approx (-8.0).epsilon (0.01));
    CHECK (high->getVolumePlugin()->getPan() == doctest::Approx (0.35));

    const auto tracks = te::getAudioTracks (s.edit);
    REQUIRE (tracks.size() == 3);
    CHECK (tracks[0] == s.lead);
    CHECK (tracks[1] == high);
    CHECK (s.part ("thirdAbove")->getName() == "Lead Third Above 2");

    REQUIRE (s.edit.getUndoManager().undo());
    CHECK (te::getAudioTracks (s.edit).size() == 1);
    CHECK (sung (*s.lead) == "60 64 67");
}

TEST_CASE ("harmony: a double is the same notes, a little early or late and off pitch")
{
    Song s { 60, 62, 64, 65, 67 };
    auto& leadClip = clipOf (*s.lead);
    // A gap before the last note, and a drawn pitch over the first two.
    leadClip.getSequence().getNotes().getLast()->setStartAndLength (tracktion::BeatPosition::fromBeats (6), tracktion::BeatDuration::fromBeats (1), nullptr);
    vocals::setCurve (leadClip, vocal::Param::pitch, { { 0.5, 100.0f }, { 1.5, 100.0f } }, nullptr);

    auto* first = s.part ("double");
    auto* second = s.part ("double");
    CHECK (sung (*first) == sung (*s.lead));

    const auto beatsPerSecond = s.edit.tempoSequence.getBeatsPerSecondAt ({});
    const auto& lead = leadClip.getSequence().getNotes();
    const auto& one = clipOf (*first).getSequence().getNotes();
    const auto& two = clipOf (*second).getSequence().getNotes();
    double most = 0, apart = 0;
    for (int i = 0; i < lead.size(); ++i)
    {
        most = juce::jmax (most, std::abs ((one[i]->getStartBeat() - lead[i]->getStartBeat()).inBeats()) / beatsPerSecond);
        apart = juce::jmax (apart, std::abs ((one[i]->getStartBeat() - two[i]->getStartBeat()).inBeats()) / beatsPerSecond);
    }
    CHECK (most > 0.003);
    CHECK (most <= 0.0151);
    CHECK (apart > 0.001); // two doubles differ from each other too

    // Sung in one breath stays joined; the rest before the last note stays a rest.
    for (int i = 0; i < 3; ++i)
        CHECK (one[i]->getEndBeat().inBeats() == doctest::Approx (one[i + 1]->getStartBeat().inBeats()));
    CHECK (one[4]->getStartBeat().inBeats() - one[3]->getEndBeat().inBeats() > 1.9);

    // The drawn pitch is still there, give or take the wander, and nothing slopes into it.
    vocal::Curve curve;
    curve.points = vocals::curveOf (clipOf (*first), vocal::Param::pitch);
    CHECK (std::abs (curve.valueAt (1.0) - 100.0f) <= 8.0f);
    CHECK (std::abs (curve.valueAt (0.49)) <= 8.0f);
    CHECK (std::abs (curve.valueAt (3.5)) <= 8.0f);
    CHECK (std::abs (curve.valueAt (3.5)) > 0.0f);
    CHECK (vocals::curveOf (leadClip, vocal::Param::pitch).size() == 2);
}

TEST_CASE ("harmony: a clip with takes is harmonised in the take that plays")
{
    Song s { 60, 62 };
    songkey::setKey (s.edit, songkey::Key { 0, "Major" }, nullptr);
    auto& clip = clipOf (*s.lead);
    const auto now = miditakes::contentsOf (clip);
    clip.getSequence().getNotes()[0]->setNoteNumber (67, nullptr);
    const auto other = miditakes::contentsOf (clip);
    miditakes::setTakes (clip, { now[0], other[0] }, 1, nullptr);

    auto* part = s.part ("thirdAbove");
    CHECK (sung (*part) == "71 65");
    CHECK (miditakes::count (clipOf (*part)) == 1);
    CHECK (miditakes::count (clip) == 2);
}
