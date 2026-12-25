// Sections (engine/daw/Sections; arranging step 3b): duplicating, deleting and moving the stretch
// between two markers, with every track's clips, automation, tempo, time signatures and markers,
// in one undo step.
#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/Folders.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/Project.h"
#include "daw/Sections.h"
#include "daw/SongEnd.h"
#include "daw/Takes.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;

namespace
{
    double beatOf (te::Edit& edit, tracktion::TimePosition t)    { return edit.tempoSequence.toBeats (t).inBeats(); }
    double timeOf (te::Edit& edit, double beat)                   { return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds(); }

    /** A test song at 120 BPM in 4/4: markers A (bar 1), B (bar 3), C (bar 5); one instrument
        track with a clip per bar pair named by its start beat, one crossing B's start, and a
        note in each; a volume curve; a tempo change inside B. */
    struct Song
    {
        std::unique_ptr<Project> project;
        te::AudioTrack* track = nullptr;
        te::Edit& edit() const    { return project->getEdit(); }

        juce::String marker (const juce::String& name) const
        {
            for (const auto& m : markers::listOf (edit()))
                if (m.name == name)
                    return m.id;
            return {};
        }

        /** "name@startBeat-endBeat" for every clip, sorted by start. */
        juce::String clips() const
        {
            std::vector<std::pair<double, juce::String>> list;
            for (auto* clip : track->getClips())
            {
                const auto pos = clip->getPosition();
                const auto s = beatOf (edit(), pos.getStart()), e = beatOf (edit(), pos.getEnd());
                list.emplace_back (s, clip->getName() + "@" + juce::String (s, 3) + "-" + juce::String (e, 3));
            }
            std::sort (list.begin(), list.end());
            juce::StringArray out;
            for (const auto& [s, text] : list)
                out.add (text);
            return out.joinIntoString (" ");
        }

        juce::String markerList() const
        {
            juce::StringArray out;
            for (const auto& m : markers::listOf (edit()))
                out.add (m.name + "@" + juce::String (m.beat, 3));
            return out.joinIntoString (" ");
        }

        juce::String tempos() const
        {
            juce::StringArray out;
            for (const auto& c : tempo::changesOf (edit()))
                out.add (juce::String (c.beat, 3) + ":" + juce::String (c.bpm, 1) + (c.ramp ? "~" : ""));
            return out.joinIntoString (" ");
        }

        /** The note's start beat in the song for each clip's notes (song beats), sorted. */
        std::vector<double> noteBeats() const
        {
            std::vector<double> out;
            for (auto* clip : track->getClips())
                if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                    for (auto* n : midi->getSequence().getNotes())
                    {
                        const auto t = midi->getTimeOfContentBeat (n->getBeatPosition());
                        if (midi->getPosition().time.contains (t))
                            out.push_back (beatOf (edit(), t));
                    }
            std::sort (out.begin(), out.end());
            return out;
        }
    };

    Song makeSong()
    {
        Song s;
        s.project = Project::createUntitled (engine());
        auto& edit = s.edit();
        CHECK (tempo::setBpm (edit, 0, 120.0).isEmpty());

        s.track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
        REQUIRE (s.track != nullptr);
        instruments::setKind (*s.track, "instrument");
        instruments::appendUserPlugin (*s.track, instruments::create (edit, "keys"));

        // Clips [0,4), [6,10) (crossing B at 8), [12,16), [16,20); a note at each clip's start + 1.
        for (auto [from, to] : { std::pair { 0.0, 4.0 }, std::pair { 6.0, 10.0 }, std::pair { 12.0, 16.0 }, std::pair { 16.0, 20.0 } })
        {
            auto clip = s.track->insertMIDIClip (juce::String ((int) from), { tracktion::TimePosition::fromSeconds (timeOf (edit, from)),
                                                                             tracktion::TimePosition::fromSeconds (timeOf (edit, to)) }, nullptr);
            REQUIRE (clip != nullptr);
            clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
            if (from == 6.0) // and one after the cut at 8: content beat 3 = song beat 9
                clip->getSequence().addNote (62, tracktion::BeatPosition::fromBeats (3.0), tracktion::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
        }

        CHECK (markers::add (edit, 0.0, "A", {}).isEmpty());
        CHECK (markers::add (edit, 8.0, "B", "red").isEmpty());
        CHECK (markers::add (edit, 16.0, "C", {}).isEmpty());
        CHECK (tempo::add (edit, 12.0, 60.0).isEmpty());   // inside B
        edit.getUndoManager().beginNewTransaction();
        return s;
    }
}

TEST_CASE ("sections: a section runs to the next marker; the last one to the end of the content, on a bar")
{
    auto s = makeSong();
    juce::String why;
    const auto b = sections::ofMarker (s.edit(), s.marker ("B"), why);
    REQUIRE (b.has_value());
    CHECK (b->start == doctest::Approx (8.0));
    CHECK (b->end == doctest::Approx (16.0));

    const auto c = sections::ofMarker (s.edit(), s.marker ("C"), why);
    REQUIRE (c.has_value());
    CHECK (c->end == doctest::Approx (20.0));   // the last clip ends at beat 20, on bar 6's line

    CHECK_FALSE (sections::ofMarker (s.edit(), "m99", why).has_value());
    CHECK (why.isNotEmpty());
}

TEST_CASE ("sections: duplicate copies everything in it right after it, then undo puts it all back")
{
    auto s = makeSong();
    auto& edit = s.edit();
    const auto clipsBefore = s.clips(), markersBefore = s.markerList(), temposBefore = s.tempos();
    const auto notesBefore = s.noteBeats();

    CHECK (sections::duplicate (edit, s.marker ("B")).isEmpty());

    // The clip across B's start is cut there; B's clips are copied to [16, 24); C's move along by 8.
    CHECK (s.clips() == "0@0.000-4.000 6@6.000-8.000 6@8.000-10.000 12@12.000-16.000 6@16.000-18.000 12@20.000-24.000 16@24.000-28.000");
    CHECK (s.markerList() == "A@0.000 B@8.000 B@16.000 C@24.000");
    CHECK (markers::listOf (edit)[2].colour == "red");
    // The tempo: 60 from 12 (inside B); the copy starts at 120 (as B does) and has its own change
    // to 60 at 20; after it, 60 carries on as before (so no change at 24).
    CHECK (s.tempos() == "0.000:120.0 12.000:60.0 16.000:120.0 20.000:60.0");
    // Notes stay on their beats; B's notes (9, 13) are copied (17, 21); C's (17) moves to 25.
    CHECK (s.noteBeats() == std::vector<double> { 1, 7, 9, 13, 17, 21, 25 });

    edit.getUndoManager().undo();
    CHECK (s.clips() == clipsBefore);
    CHECK (s.markerList() == markersBefore);
    CHECK (s.tempos() == temposBefore);
    CHECK (s.noteBeats() == notesBefore);
}

TEST_CASE ("sections: delete takes it out and closes the gap")
{
    auto s = makeSong();
    auto& edit = s.edit();

    CHECK (sections::remove (edit, s.marker ("B")).isEmpty());
    CHECK (s.clips() == "0@0.000-4.000 6@6.000-8.000 16@8.000-12.000");
    CHECK (s.markerList() == "A@0.000 C@8.000");
    // B's tempo change goes with it; what played at B's end (60) plays from where it was.
    CHECK (s.tempos() == "0.000:120.0 8.000:60.0");
    CHECK (s.noteBeats() == std::vector<double> { 1, 7, 9 });

    edit.getUndoManager().undo();
    CHECK (s.markerList() == "A@0.000 B@8.000 C@16.000");
}

TEST_CASE ("sections: move puts it before another marker, or at the end")
{
    SUBCASE ("C before B")
    {
        auto s = makeSong();
        CHECK (sections::move (s.edit(), s.marker ("C"), s.marker ("B")).isEmpty());
        CHECK (s.markerList() == "A@0.000 C@8.000 B@12.000");
        CHECK (s.clips() == "0@0.000-4.000 6@6.000-8.000 16@8.000-12.000 6@12.000-14.000 12@16.000-20.000");
        CHECK (s.noteBeats() == std::vector<double> { 1, 7, 9, 13, 17 });
        // C played at 60 (B's change carried on into it); B starts at 120 and changes at 16.
        CHECK (s.tempos() == "0.000:120.0 8.000:60.0 12.000:120.0 16.000:60.0");
    }

    SUBCASE ("A to the end")
    {
        auto s = makeSong();
        CHECK (sections::move (s.edit(), s.marker ("A"), {}).isEmpty());
        CHECK (s.markerList() == "B@0.000 C@8.000 A@12.000");
        CHECK (s.clips() == "6@0.000-2.000 12@4.000-8.000 16@8.000-12.000 0@12.000-16.000 6@18.000-20.000");
    }

    SUBCASE ("onto itself: nothing to do; inside itself: refused")
    {
        auto s = makeSong();
        const auto before = s.clips();
        CHECK (sections::move (s.edit(), s.marker ("B"), s.marker ("C")).isEmpty());   // B already ends at C
        CHECK (s.clips() == before);
        CHECK (sections::insertCopy (s.edit(), { 8.0, 16.0 }, 12.0).isNotEmpty());
    }
}

TEST_CASE ("sections: a gliding tempo keeps its shape on both sides of the edit")
{
    // 120 at the start gliding to 60 at beat 12: 80 where B starts.
    auto s = makeSong();
    CHECK (tempo::setRamp (s.edit(), 0, true).isEmpty());

    SUBCASE ("B again after itself: the end of the glide again")
    {
        CHECK (sections::duplicate (s.edit(), s.marker ("B")).isEmpty());
        CHECK (s.tempos() == "0.000:120.0~ 12.000:60.0 16.000:80.0~ 20.000:60.0");
    }

    SUBCASE ("without A: the rest of the glide")
    {
        CHECK (sections::remove (s.edit(), s.marker ("A")).isEmpty());
        CHECK (s.tempos() == "0.000:80.0~ 4.000:60.0");
    }

    SUBCASE ("without B: A slows as far as it did, then C's tempo")
    {
        const auto before = timeOf (s.edit(), 7.5);
        CHECK (sections::remove (s.edit(), s.marker ("B")).isEmpty());
        CHECK (s.tempos() == "0.000:120.0~ 7.938:80.3 8.000:60.0");
        CHECK (timeOf (s.edit(), 7.5) == doctest::Approx (before).epsilon (0.001));
        CHECK (s.clips() == "0@0.000-4.000 6@6.000-8.000 16@8.000-12.000");
    }
}

TEST_CASE ("sections: automation is copied and shifted, holding its value at the edges")
{
    auto s = makeSong();
    auto& edit = s.edit();
    auto* volume = s.track->getVolumePlugin();
    REQUIRE (volume != nullptr);
    auto& param = *volume->volParam;

    // 0.2 at beat 0, rising to 0.8 at beat 16, flat after.
    juce::Array<juce::var> flat { timeOf (edit, 0.0), 0.2, 0.0, timeOf (edit, 16.0), 0.8, 0.0 };
    REQUIRE (automation::setPoints (param, flat, nullptr));
    const auto valueAt = [&] (double beat) { return te::getValueAt (param, tracktion::TimePosition::fromSeconds (timeOf (edit, beat))); };
    const auto at10 = valueAt (10.0), at14 = valueAt (14.0);

    CHECK (sections::duplicate (edit, s.marker ("B")).isEmpty());
    CHECK (valueAt (10.0) == doctest::Approx (at10).epsilon (0.01));   // the original
    CHECK (valueAt (18.0) == doctest::Approx (at10).epsilon (0.01));   // the copy
    CHECK (valueAt (22.0) == doctest::Approx (at14).epsilon (0.01));
    CHECK (valueAt (26.0) == doctest::Approx (0.8).epsilon (0.01));    // after it, as after B before

    edit.getUndoManager().undo();
    CHECK (valueAt (10.0) == doctest::Approx (at10).epsilon (0.01));
    CHECK (valueAt (22.0) == doctest::Approx (0.8).epsilon (0.01));
}

TEST_CASE ("sections: a folder's automation is copied and shifted like a track's")
{
    auto s = makeSong();
    auto& edit = s.edit();
    auto* folder = folders::create (edit, "Folder", juce::Colours::orange, te::TrackInsertPoint (*s.track, true));
    REQUIRE (folder != nullptr);
    auto& param = *folders::volumeOf (*folder)->volParam;

    juce::Array<juce::var> flat { timeOf (edit, 0.0), 0.2, 0.0, timeOf (edit, 16.0), 0.8, 0.0 };
    REQUIRE (automation::setPoints (param, flat, nullptr));
    const auto valueAt = [&] (double beat) { return te::getValueAt (param, tracktion::TimePosition::fromSeconds (timeOf (edit, beat))); };
    const auto at10 = valueAt (10.0);

    CHECK (sections::duplicate (edit, s.marker ("B")).isEmpty());
    CHECK (valueAt (18.0) == doctest::Approx (at10).epsilon (0.01));   // the copy
    CHECK (valueAt (26.0) == doctest::Approx (0.8).epsilon (0.01));    // after it

    edit.getUndoManager().undo();
    CHECK (valueAt (22.0) == doctest::Approx (0.8).epsilon (0.01));
}

TEST_CASE ("sections: markers off bar lines are refused in a song with time signature changes; the end marker moves along")
{
    auto s = makeSong();
    auto& edit = s.edit();

    songend::setManualEnd (edit, timeOf (edit, 20.0), nullptr);
    CHECK (sections::duplicate (edit, s.marker ("B")).isEmpty());
    REQUIRE (songend::manualEnd (edit).has_value());
    CHECK (edit.tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (*songend::manualEnd (edit))).inBeats() == doctest::Approx (28.0));
    edit.getUndoManager().undo();

    CHECK (tempo::addMeter (edit, 6, 3).isEmpty());          // 3/4 from bar 6 (beat 20)
    CHECK (markers::move (edit, s.marker ("C"), 17.0).isEmpty()); // off the bar line
    const auto before = s.clips();
    CHECK (sections::duplicate (edit, s.marker ("B")).contains ("bar line"));
    CHECK (s.clips() == before);
}

TEST_CASE ("sections: take folders are cut at the edges, copied and moved like clips")
{
    auto s = makeSong();
    auto& edit = s.edit();
    auto vocal = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (vocal != nullptr);

    // A folder from 1 s to 5 s (beats 2 to 10 at 120 BPM): across B's start at 4 s.
    const auto file = writeSine (s.project->getAudioFolder().getChildFile ("Take.wav"), 6.0, 440.0, 0.3f);
    takes::Folder f;
    f.id = takes::newId (edit);
    f.name = "Vocal";
    (void) takes::addTakes (f, { { 0, {}, file, 1.0, 5.0, 0, 0 } });
    takes::store (*vocal, f, nullptr);
    edit.getUndoManager().beginNewTransaction();

    const auto starts = [&]
    {
        std::vector<double> out;
        for (const auto& folder : takes::foldersOf (*vocal))
            out.push_back (std::round (folder.start * 1000.0) / 1000.0);
        std::sort (out.begin(), out.end());
        return out;
    };

    CHECK (sections::duplicate (edit, s.marker ("B")).isEmpty());
    // Cut at 4 s; the part in B (4-5 s, beats 8-10) is copied to beat 16: 6 s at 120 BPM to
    // beat 12, then 4 s at 60 BPM: 10 s.
    CHECK (starts() == std::vector<double> { 1.0, 4.0, 10.0 });
    for (const auto& folder : takes::foldersOf (*vocal))
        if (folder.start > 9.0)
            CHECK (folder.end - folder.start == doctest::Approx (1.0));

    edit.getUndoManager().undo();
    CHECK (starts() == std::vector<double> { 1.0 });
}
