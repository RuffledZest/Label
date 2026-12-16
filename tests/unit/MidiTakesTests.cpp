#include "TestHelpers.h"
#include "daw/Controllers.h"
#include "daw/Instruments.h"
#include "daw/MidiTakes.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Tempo.h"
#include "daw/Vocals.h"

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

    /** A take's events of one type, as "beat=value" in beat order. */
    juce::String eventsOfType (const juce::var& content, int type)
    {
        juce::StringArray out;
        if (auto* flat = content["events"].getArray())
            for (int i = 0; i + 3 < flat->size(); i += 4)
                if ((int) (*flat)[i + 1] == type)
                    out.add (juce::String ((double) (*flat)[i], 2) + "=" + juce::String ((int) (*flat)[i + 2]));
        return out.joinIntoString (" ");
    }

    /** Adds a pass as Tracktion's take list holds it: one note of this pitch at edit time `at`. */
    void addPass (te::MidiClip& clip, int pitch, double at)
    {
        juce::MidiMessageSequence pass;
        pass.addEvent (juce::MidiMessage::noteOn (1, pitch, (juce::uint8) 100), at);
        pass.addEvent (juce::MidiMessage::noteOff (1, pitch), at + 0.25);
        pass.updateMatchedPairs();
        clip.addTake (pass, te::MidiList::NoteAutomationType::none);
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
    CHECK (eventsOfType (takes[0], 1) == "0.00=" + juce::String (90 << 7)); // cc1 (Tracktion units): the value in effect, at the start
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
    CHECK (saved["takes"][1]["events"].size() == 4); // the pitch bend event: beat, type, value, metadata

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

TEST_CASE ("MIDI takes keep every event of their own, however many: aftertouch and program changes too")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& clip = addClip (addTrack (edit), 0, 64);
    miditakes::setTakes (clip, { take (60), take (62) }, 1, nullptr);

    // The playing take: a dense pitch-bend lane (past a lane's edit limit) and aftertouch. The
    // bends go into the list's state directly (addControllerEvent searches every event to return
    // the new one: seconds here).
    auto& sequence = clip.getSequence();
    const auto bends = controllers::maxEvents + 4000;
    for (int i = 0; i < bends; ++i)
        sequence.state.addChild (te::MidiControllerEvent::createControllerEvent (tracktion::BeatPosition::fromBeats (i * 0.003),
                                                                                  te::MidiControllerEvent::pitchWheelType, 8192 + i % 100),
                                 -1, nullptr);
    sequence.addControllerEvent (tracktion::BeatPosition::fromBeats (1.0), te::MidiControllerEvent::channelPressureType, 70 << 7, nullptr);
    sequence.addControllerEvent ({}, te::MidiControllerEvent::programChangeType, 5 << 7, nullptr);

    REQUIRE (miditakes::select (clip, 0, nullptr));
    CHECK (sequence.getNumControllerEvents() == 0); // take 1 has none of them

    REQUIRE (miditakes::select (clip, 1, nullptr));
    CHECK (sequence.getNumControllerEvents() == bends + 2);
    int pressure = 0, programs = 0;
    for (auto* e : sequence.getControllerEvents())
    {
        pressure += e->getType() == te::MidiControllerEvent::channelPressureType && e->getControllerValue() == (70 << 7);
        programs += e->getType() == te::MidiControllerEvent::programChangeType && e->getControllerValue() == (5 << 7);
    }
    CHECK (pressure == 1);
    CHECK (programs == 1);
}

TEST_CASE ("MIDI takes: choosing a take is one undo step that puts every note and event back in place")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& clip = addClip (addTrack (edit), 0, 16);
    miditakes::setTakes (clip, { take (60), take (62) }, 1, nullptr);

    auto& sequence = clip.getSequence();
    for (int i = 0; i < 300; ++i)
        sequence.addControllerEvent (tracktion::BeatPosition::fromBeats ((i * 7 % 300) * 0.05), i % 3 == 0 ? 1 : te::MidiControllerEvent::pitchWheelType,
                                     (i * 37) % 16384, nullptr);
    for (int i = 0; i < 20; ++i)
        sequence.addNote (50 + i, tracktion::BeatPosition::fromBeats (i * 0.5), tracktion::BeatDuration::fromBeats (0.25), 90, 0, nullptr);

    const auto contents = [&]
    {
        juce::String text;
        for (auto* e : sequence.getControllerEvents())
            text << e->getBeatPosition().inBeats() << ':' << e->getType() << '=' << e->getControllerValue() << ' ';
        for (auto* n : sequence.getNotes())
            text << n->getNoteNumber() << '@' << n->getStartBeat().inBeats() << ' ';
        return text;
    };
    const auto before = contents();

    auto& undo = edit.getUndoManager();
    undo.beginNewTransaction();
    REQUIRE (miditakes::select (clip, 0, &undo));
    CHECK (sequence.getNumControllerEvents() == 0);
    CHECK (playing (clip) == "60@0.00");

    REQUIRE (undo.undo());
    CHECK (miditakes::current (clip) == 1);
    CHECK (contents() == before);

    REQUIRE (undo.redo());
    CHECK (miditakes::current (clip) == 0);
    CHECK (sequence.getNumControllerEvents() == 0);
    CHECK (playing (clip) == "60@0.00");
}

TEST_CASE ("MIDI takes: what was there before is never dropped, and recording again over takes keeps them all")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& track = addTrack (edit);
    tempo::setBpm (edit, 0, 120.0); // a beat is half a second

    SUBCASE ("a long jam: the newest passes up to the limit, and the old notes as take 1")
    {
        auto& old = addClip (track, 0, 4);
        old.getSequence().addNote (48, {}, tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

        auto& recorded = addClip (track, 0, 4);
        recorded.getSequence().addNote (60, {}, tracktion::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
        for (int i = 1; i < miditakes::maxTakes + 6; ++i)
            addPass (recorded, 60 + i % 12, 0.0);

        miditakes::fromRecording (recorded, nullptr);
        const auto takes = miditakes::contentsOf (recorded);
        REQUIRE (takes.size() == miditakes::maxTakes + 1);
        CHECK ((int) takes[0]["notes"][0]["pitch"] == 48);
        CHECK (miditakes::current (recorded) == miditakes::maxTakes);
    }

    SUBCASE ("over a clip with three takes: all three, then the new pass")
    {
        auto& old = addClip (track, 4, 8);
        miditakes::setTakes (old, { take (60), take (62), take (64) }, 1, nullptr);

        auto& recorded = addClip (track, 4, 8);
        recorded.getSequence().addNote (67, {}, tracktion::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
        miditakes::fromRecording (recorded, nullptr);

        const auto takes = miditakes::contentsOf (recorded);
        REQUIRE (takes.size() == 4);
        CHECK ((int) takes[0]["notes"][0]["pitch"] == 60);
        CHECK ((int) takes[1]["notes"][0]["pitch"] == 62);
        CHECK ((int) takes[2]["notes"][0]["pitch"] == 64);
        CHECK ((int) takes[3]["notes"][0]["pitch"] == 67);
        CHECK (miditakes::current (recorded) == 3);
    }
}

TEST_CASE ("MIDI takes: take 1 starts with the values in effect where each old clip starts being heard")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& track = addTrack (edit);
    tempo::setBpm (edit, 0, 120.0);
    auto& tempos = edit.tempoSequence;

    // Content from beat 0 with sustain down at beat 1, but the clip is trimmed to start at beat 2.
    // Tracktion still sends that sustain as the clip starts (and an export starts with it), so it
    // is in effect, as is the mod wheel at beat 3.
    auto& old = addClip (track, 0, 8);
    old.getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (1.0), 64, 127 << 7, nullptr);
    old.getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (3.0), 1, 40 << 7, nullptr);
    old.setStart (tempos.toTime (tracktion::BeatPosition::fromBeats (2.0)), true, false);
    REQUIRE (old.getPosition().getStart().inSeconds() == doctest::Approx (1.0));

    auto& recorded = addClip (track, 4, 8);
    miditakes::fromRecording (recorded, nullptr);
    const auto takes = miditakes::contentsOf (recorded);
    REQUIRE (takes.size() == 2);
    CHECK (eventsOfType (takes[0], 64) == "0.00=" + juce::String (127 << 7));
    CHECK (eventsOfType (takes[0], 1) == "0.00=" + juce::String (40 << 7));

    // An old clip that starts inside the recording: its value is carried to where it starts.
    auto& later = addClip (track, 13, 16);
    later.getSequence().addControllerEvent ({}, 1, 90 << 7, nullptr);
    auto& over = addClip (track, 12, 16);
    miditakes::fromRecording (over, nullptr);
    CHECK (eventsOfType (miditakes::contentsOf (over)[0], 1) == "1.00=" + juce::String (90 << 7));
}

TEST_CASE ("MIDI takes on a vocal track carry their Vocal Editor curves")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& track = addTrack (edit);
    instruments::setKind (track, "vocal");
    tempo::setBpm (edit, 0, 120.0);

    // An old vocal clip over beats 0-8 with a pitch curve rising from 0 to 800 cents.
    auto& old = addClip (track, 0, 8);
    old.getSequence().addNote (60, tracktion::BeatPosition::fromBeats (4.5), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    vocals::setCurve (old, vocal::Param::pitch, { { 0.0, 0.0f }, { 6.0, 600.0f }, { 8.0, 800.0f } }, nullptr);

    auto& recorded = addClip (track, 4, 8);
    recorded.getSequence().addNote (62, {}, tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    miditakes::fromRecording (recorded, nullptr);

    // The new pass plays, with no curve; take 1 has the old curve's stretch (from 400 cents), and
    // 0 (no curve) after it.
    CHECK (vocals::curveOf (recorded, vocal::Param::pitch).empty());
    REQUIRE (miditakes::select (recorded, 0, nullptr));
    const auto curve = vocals::curveOf (recorded, vocal::Param::pitch);
    REQUIRE (curve.size() == 4);
    CHECK (curve[0].first == doctest::Approx (0.0));
    CHECK (curve[0].second == doctest::Approx (400.0f));
    CHECK (curve[1].first == doctest::Approx (2.0));
    CHECK (curve[1].second == doctest::Approx (600.0f));
    CHECK (curve[2].first == doctest::Approx (4.0).epsilon (0.001));
    CHECK (curve[2].second == doctest::Approx (800.0f).epsilon (0.001));
    CHECK (curve[3].first == doctest::Approx (4.0));
    CHECK (curve[3].second == doctest::Approx (0.0f));
    REQUIRE (miditakes::select (recorded, 1, nullptr));
    CHECK (vocals::curveOf (recorded, vocal::Param::pitch).empty());
}

TEST_CASE ("MIDI takes on a vocal track: one old clip's curve doesn't spill onto a neighbour without one")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& track = addTrack (edit);
    instruments::setKind (track, "vocal");
    tempo::setBpm (edit, 0, 120.0);

    // Clip A (beats 0-2) sings 200 cents sharp all along; clip B (2-4) has no curve.
    auto& a = addClip (track, 0, 2);
    vocals::setCurve (a, vocal::Param::pitch, { { 0.0, 200.0f }, { 2.0, 200.0f } }, nullptr);
    auto& b = addClip (track, 2, 4);
    b.getSequence().addNote (64, {}, tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

    auto& recorded = addClip (track, 0, 4);
    miditakes::fromRecording (recorded, nullptr);
    REQUIRE (miditakes::select (recorded, 0, nullptr));

    const auto curve = vocals::curveOf (recorded, vocal::Param::pitch);
    const auto valueAt = [&] (double beat)
    {
        float value = curve.front().second;
        for (size_t i = 0; i < curve.size(); ++i)
            if (curve[i].first <= beat)
                value = i + 1 < curve.size() && curve[i + 1].first > curve[i].first
                            ? curve[i].second + (curve[i + 1].second - curve[i].second) * (float) ((beat - curve[i].first) / (curve[i + 1].first - curve[i].first))
                            : curve[i].second;
        return value;
    };
    CHECK (valueAt (1.0) == doctest::Approx (200.0f));
    CHECK (valueAt (2.5) == doctest::Approx (0.0f));
    CHECK (valueAt (3.9) == doctest::Approx (0.0f));
}
