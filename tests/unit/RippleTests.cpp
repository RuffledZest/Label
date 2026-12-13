// Ripple editing (engine/daw/Ripple; arranging step 5): what follows on a track moves with an edit,
// take folders included; other tracks stay; gaps close after deletes; the switch is saved.
#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Ripple.h"
#include "daw/Takes.h"

using namespace label;
using namespace label::test;

namespace
{
    /** "0-2 4-6": each clip's start and end in seconds, take folders as [start-end]. */
    juce::String layout (te::AudioTrack& track)
    {
        std::vector<std::pair<double, juce::String>> items;
        for (auto* clip : track.getClips())
            if (takes::folderIdOf (*clip).isEmpty())
                items.emplace_back (clip->getPosition().getStart().inSeconds(),
                                    juce::String (clip->getPosition().getStart().inSeconds(), 2) + "-" + juce::String (clip->getPosition().getEnd().inSeconds(), 2));
        for (const auto& f : takes::foldersOf (track))
            items.emplace_back (f.start, "[" + juce::String (f.start, 2) + "-" + juce::String (f.end, 2) + "]");
        std::sort (items.begin(), items.end());
        juce::StringArray out;
        for (auto& [start, text] : items)
            out.add (text);
        return out.joinIntoString (" ");
    }

    te::MidiClip* clipAt (te::AudioTrack& track, double start, double end)
    {
        return track.insertMIDIClip ({ tracktion::TimePosition::fromSeconds (start), tracktion::TimePosition::fromSeconds (end) }, nullptr).get();
    }
}

TEST_CASE ("ripple: shift moves what starts at or after a time, except the edited clip, on one track")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto a = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto b = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto* first = clipAt (*a, 0, 2);
    clipAt (*a, 4, 6);
    clipAt (*a, 8, 9);
    clipAt (*b, 4, 6);
    auto& um = edit.getUndoManager();
    um.beginNewTransaction();

    // As if the first clip moved 1 s later: the two after it follow; track b doesn't.
    first->setStart (tracktion::TimePosition::fromSeconds (1.0), false, true);
    ripple::shift (*a, 0.0, 1.0, { first->itemID.toString() }, &um);
    CHECK (layout (*a) == "1.00-3.00 5.00-7.00 9.00-10.00");
    CHECK (layout (*b) == "4.00-6.00");

    // Earlier, past 0: nothing goes before the start of the song.
    ripple::shift (*a, 5.0, -20.0, {}, &um);
    CHECK (layout (*a) == "0.00-1.00 0.00-2.00 1.00-3.00");

    um.undo();
    CHECK (layout (*a) == "0.00-2.00 4.00-6.00 8.00-9.00");
}

TEST_CASE ("ripple: deleted spans close up, later ones first; take folders move too")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    clipAt (*track, 0, 2);
    clipAt (*track, 4, 6);
    clipAt (*track, 8, 9);

    const auto file = writeSine (song->getAudioFolder().getChildFile ("Take.wav"), 4.0, 440.0, 0.3f);
    takes::Folder f;
    f.id = takes::newId (edit);
    f.name = "Vocal";
    (void) takes::addTakes (f, { { 0, {}, file, 10.0, 12.0, 0, 0 } });
    takes::store (*track, f, nullptr);
    REQUIRE (layout (*track) == "0.00-2.00 4.00-6.00 8.00-9.00 [10.00-12.00]");

    // Delete the clips at 0-2 and 4-6: what came after each moves up by its length.
    for (auto* clip : juce::Array<te::Clip*> (track->getClips()))
        if (clip->getPosition().getStart().inSeconds() < 7.0 && takes::folderIdOf (*clip).isEmpty())
            clip->removeFromParent();

    ripple::closeGaps ({ { track.get(), 0, 2 }, { track.get(), 4, 6 } }, &edit.getUndoManager());
    CHECK (layout (*track) == "4.00-5.00 [6.00-8.00]");
}

TEST_CASE ("ripple: overlapping deleted spans close as one")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    clipAt (*track, 16, 18);
    clipAt (*track, 20, 21);

    // A 10-14 and B 12-16 were deleted: one 6 s gap (10-16), so E (16) goes to 10 and D (20) to 14.
    ripple::closeGaps ({ { track.get(), 10, 14 }, { track.get(), 12, 16 } }, &edit.getUndoManager());
    CHECK (layout (*track) == "10.00-12.00 14.00-15.00");
}

TEST_CASE ("ripple: openGaps is closeGaps' inverse: spans closed then opened again put every clip back")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    // Clips at 2-4 (kept, between the cut ones), 8-9 and 12-13 (after them); 0-2 and 6-8 are cut.
    clipAt (*track, 2, 4);
    clipAt (*track, 8, 9);
    clipAt (*track, 12, 13);
    const std::vector<ripple::Span> cut { { track.get(), 0, 2 }, { track.get(), 6, 8 } };
    auto& um = edit.getUndoManager();

    ripple::closeGaps (cut, &um);
    CHECK (layout (*track) == "0.00-2.00 4.00-5.00 8.00-9.00");

    // Reopened where the cut clips go back: the one between them returns to 2-4, the rest too.
    ripple::openGaps (cut, &um);
    CHECK (layout (*track) == "2.00-4.00 8.00-9.00 12.00-13.00");

    // A span opened then closed (an insert that failed): nothing moved.
    ripple::openGaps ({ { track.get(), 3, 5 } }, &um);
    CHECK (layout (*track) == "2.00-4.00 10.00-11.00 14.00-15.00");
    ripple::closeGaps ({ { track.get(), 3, 5 } }, &um);
    CHECK (layout (*track) == "2.00-4.00 8.00-9.00 12.00-13.00");
}

TEST_CASE ("ripple: the switch is off by default, and saved with the song")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    CHECK_FALSE (ripple::isOn (edit));
    CHECK_FALSE (format::write (edit, temp.dir)["playback"].hasProperty ("ripple"));

    ripple::setOn (edit, true);
    CHECK (ripple::isOn (edit));
    const auto json = juce::JSON::parse (juce::JSON::toString (format::write (edit, temp.dir)));
    CHECK ((bool) json["playback"]["ripple"]);

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), temp.dir, warnings).wasOk());
    CHECK (ripple::isOn (reopened->getEdit()));
}
