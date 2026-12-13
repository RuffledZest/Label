#include "TestHelpers.h"
#include "daw/Controllers.h"
#include "daw/MidiTakes.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;

namespace
{
    te::AudioTrack& addTrack (te::Edit& edit)
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        return *track;
    }

    te::MidiClip& addClip (te::AudioTrack& track, double fromBeat, double toBeat)
    {
        auto& tempos = track.edit.tempoSequence;
        auto clip = track.insertMIDIClip ({ tempos.toTime (tracktion::BeatPosition::fromBeats (fromBeat)),
                                            tempos.toTime (tracktion::BeatPosition::fromBeats (toBeat)) }, nullptr);
        REQUIRE (clip != nullptr);
        return *clip;
    }

    /** A take with one note of this pitch at this beat. */
    juce::var take (int pitch, double start = 0.0)
    {
        return juce::JSON::parse ("{ \"notes\": [ { \"pitch\": " + juce::String (pitch) + ", \"start\": " + juce::String (start)
                                  + ", \"length\": 1, \"velocity\": 100 } ] }");
    }

    /** The pitches the clip plays now, in time order. */
    juce::String playing (const te::MidiClip& clip)
    {
        juce::StringArray out;
        for (auto* n : clip.getSequence().getNotes())
            out.add (juce::String (n->getNoteNumber()) + "@" + juce::String (n->getStartBeat().inBeats(), 2));
        return out.joinIntoString (" ");
    }
}

TEST_CASE ("MIDI takes: choose, edit, delete and keep, each undoable")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    auto& clip = addClip (addTrack (edit), 0, 4);

    CHECK (miditakes::count (clip) == 1);
    CHECK (miditakes::current (clip) == 0);

    um.beginNewTransaction();
    miditakes::setTakes (clip, { take (60), take (62), take (64) }, 2, &um);
    CHECK (miditakes::count (clip) == 3);
    CHECK (miditakes::current (clip) == 2);
    CHECK (playing (clip) == "64@0.00");

    // Choosing a take plays it; an edit to the playing take stays with that take.
    um.beginNewTransaction();
    REQUIRE (miditakes::select (clip, 0, &um));
    CHECK (playing (clip) == "60@0.00");
    clip.getSequence().addNote (67, tracktion::BeatPosition::fromBeats (2.0), tracktion::BeatDuration::fromBeats (1.0), 90, 0, &um);
    REQUIRE (miditakes::select (clip, 1, &um));
    CHECK (playing (clip) == "62@0.00");
    REQUIRE (miditakes::select (clip, 0, &um));
    CHECK (playing (clip) == "60@0.00 67@2.00");
    CHECK_FALSE (miditakes::select (clip, 5, &um));

    // Undo puts back the take that played and its notes.
    um.beginNewTransaction();
    REQUIRE (miditakes::select (clip, 2, &um));
    REQUIRE (um.undo());
    CHECK (miditakes::current (clip) == 0);
    CHECK (playing (clip) == "60@0.00 67@2.00");

    // Deleting the playing take plays the one before it (or the new first one).
    um.beginNewTransaction();
    REQUIRE (miditakes::remove (clip, 0, &um).isEmpty());
    CHECK (miditakes::count (clip) == 2);
    CHECK (miditakes::current (clip) == 0);
    CHECK (playing (clip) == "62@0.00");
    CHECK (miditakes::remove (clip, 7, &um).isNotEmpty());
    REQUIRE (um.undo());
    CHECK (miditakes::count (clip) == 3);
    CHECK (playing (clip) == "60@0.00 67@2.00");

    // Keeping only the playing take makes a plain clip; deleting down to one does too.
    um.beginNewTransaction();
    miditakes::keepOnlyPlaying (clip, &um);
    CHECK (miditakes::count (clip) == 1);
    CHECK (playing (clip) == "60@0.00 67@2.00");
    CHECK (miditakes::remove (clip, 0, &um).isNotEmpty()); // its only take
    REQUIRE (um.undo());
    CHECK (miditakes::count (clip) == 3);
    REQUIRE (miditakes::remove (clip, 1, &um).isEmpty());
    REQUIRE (miditakes::remove (clip, 1, &um).isEmpty());
    CHECK (miditakes::count (clip) == 1);
    CHECK (playing (clip) == "60@0.00 67@2.00");
}

TEST_CASE ("MIDI takes: a recording's passes become takes; MIDI under it becomes the first take")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& track = addTrack (edit);
    tempo::setBpm (edit, 0, 120.0); // a beat is half a second

    // Already there: a clip from beat 0 to 8 with notes at 1 and 5, and a mod wheel step at 3.
    auto& old = addClip (track, 0, 8);
    old.getSequence().addNote (50, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    old.getSequence().addNote (52, tracktion::BeatPosition::fromBeats (5.0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    REQUIRE (controllers::setLane (old, "cc1", juce::JSON::parse ("[0, 20, 3, 90]"), nullptr).isEmpty());

    // A loop recording over beats 4-8 with two passes, as Tracktion leaves it: the first pass in
    // the clip's own list, the second as a take of its own.
    auto& recorded = addClip (track, 4, 8);
    recorded.getSequence().addNote (60, {}, tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    juce::MidiMessageSequence pass;
    pass.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 2.0);  // edit time 2 s = beat 4
    pass.addEvent (juce::MidiMessage::noteOff (1, 62), 2.5);
    pass.updateMatchedPairs();
    recorded.addTake (pass, te::MidiList::NoteAutomationType::none);
    REQUIRE (recorded.getNumTakes (false) == 2);

    auto& um = edit.getUndoManager();
    um.beginNewTransaction();
    miditakes::fromRecording (recorded, &um);

    // Takes: what was under it (the note at beat 5 = 1 into the clip, mod wheel 90 in effect from
    // the start), then each pass; the newest plays. Tracktion's own list is gone.
    CHECK (recorded.getNumTakes (false) <= 1);
    const auto takes = miditakes::contentsOf (recorded);
    REQUIRE (takes.size() == 3);
    REQUIRE (miditakes::count (recorded) == 3);
    CHECK (miditakes::current (recorded) == takes.size() - 1);
    CHECK (playing (recorded) == "62@0.00");
    REQUIRE (takes[0]["notes"].size() == 1);
    CHECK ((int) takes[0]["notes"][0]["pitch"] == 52);
    CHECK ((double) takes[0]["notes"][0]["start"] == doctest::Approx (1.0));
    CHECK (juce::JSON::toString (takes[0]["controllers"]["cc1"], true) == "[0.0, 90]");
    CHECK ((int) takes[takes.size() - 2]["notes"][0]["pitch"] == 60);

    // The clip that was there keeps what's outside the recording.
    juce::Array<te::MidiClip*> others;
    for (auto* c : track.getClips())
        if (auto* m = dynamic_cast<te::MidiClip*> (c); m != nullptr && m != &recorded)
            others.add (m);
    REQUIRE (others.size() == 1);
    CHECK (others[0]->getPosition().getEnd().inSeconds() == doctest::Approx (2.0));
    CHECK (playing (*others[0]) == "50@1.00 52@5.00"); // the later note is cut off by the clip's end

    // A recording over nothing: just its passes.
    auto& lone = addClip (track, 16, 20);
    lone.getSequence().addNote (72, {}, tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    miditakes::fromRecording (lone, &um);
    CHECK (miditakes::count (lone) == 1);
    CHECK (playing (lone) == "72@0.00");
}

TEST_CASE ("MIDI takes: saved and opened with every take; plain clips write none")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& clip = addClip (addTrack (edit), 0, 4);
    miditakes::setTakes (clip, { take (60), take (62, 1.0), take (64) }, 1, nullptr);
    REQUIRE (controllers::setLane (clip, "pitchBend", juce::JSON::parse ("[0.5, 4096]"), nullptr).isEmpty()); // on the playing take

    const auto json = juce::JSON::parse (juce::JSON::toString (format::write (edit, temp.dir)));
    const auto& saved = json["tracks"][0]["clips"][0];
    CHECK (saved["takes"].size() == 3);
    CHECK ((int) saved["take"] == 1);
    CHECK ((int) saved["notes"][0]["pitch"] == 62); // the playing take, as before for older readers
    CHECK (saved["takes"][1]["controllers"]["pitchBend"].size() == 2);

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), temp.dir, warnings).wasOk());
    auto* opened = dynamic_cast<te::MidiClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (opened != nullptr);
    CHECK (miditakes::count (*opened) == 3);
    CHECK (miditakes::current (*opened) == 1);
    CHECK (playing (*opened) == "62@1.00");
    CHECK (juce::JSON::toString (miditakes::toJson (*opened)) == juce::JSON::toString (miditakes::toJson (clip)));

    // A plain clip writes no takes.
    auto plain = Project::createUntitled (engine());
    addClip (addTrack (plain->getEdit()), 0, 4);
    CHECK_FALSE (format::write (plain->getEdit(), temp.dir)["tracks"][0]["clips"][0].hasProperty ("takes"));
}
