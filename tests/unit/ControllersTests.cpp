#include "TestHelpers.h"
#include "daw/Controllers.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"

using namespace label;
using namespace label::test;

namespace
{
    te::MidiClip& midiClip (Project& song)
    {
        auto& edit = song.getEdit();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        auto clip = track->insertMIDIClip ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (4.0) }, nullptr);
        REQUIRE (clip != nullptr);
        return *clip;
    }

    juce::var flat (std::initializer_list<double> values)
    {
        juce::Array<juce::var> out;
        for (auto v : values)
            out.add (v);
        return out;
    }

    /** Numbers as plain text (JSON keeps 0 and 0.0 apart), lanes in name order. */
    juce::String text (const juce::var& v)
    {
        if (auto* list = v.getArray())
        {
            juce::StringArray parts;
            for (const auto& x : *list)
                parts.add (juce::String ((double) x, 4));
            return "[" + parts.joinIntoString (",") + "]";
        }
        if (auto* object = v.getDynamicObject())
        {
            juce::StringArray parts;
            for (const auto& [name, value] : object->getProperties())
                parts.add (name.toString() + ":" + text (value));
            parts.sort (false);
            return "{" + parts.joinIntoString (",") + "}";
        }
        return v.toString();
    }
}

TEST_CASE ("controller lanes: names to Tracktion's types and back")
{
    CHECK (controllers::typeOf ("cc1") == 1);
    CHECK (controllers::typeOf ("cc0") == 0);
    CHECK (controllers::typeOf ("cc127") == 127);
    CHECK (controllers::typeOf ("pitchBend") == te::MidiControllerEvent::pitchWheelType);
    for (const auto* bad : { "cc128", "cc", "cc-1", "cc1x", "c1", "", "pitchbend", "cc0001" })
        CHECK_FALSE (controllers::typeOf (bad).has_value());

    CHECK (controllers::laneOf (64) == "cc64");
    CHECK (controllers::laneOf (te::MidiControllerEvent::pitchWheelType) == "pitchBend");
    CHECK (controllers::laneOf (te::MidiControllerEvent::programChangeType).isEmpty());
}

TEST_CASE ("controller lanes: set in MIDI units, one undo step, and they play")
{
    auto song = Project::createUntitled (engine());
    auto& clip = midiClip (*song);
    auto& um = song->getEdit().getUndoManager();

    CHECK (controllers::toJson (clip).isVoid());

    um.beginNewTransaction();
    // Out of order, out of range, a repeat beat (the last wins), a negative beat (dropped).
    REQUIRE (controllers::setLane (clip, "cc1", flat ({ 2, 64, 0, 0, 1, 200, 1, 127, -1, 5 }), &um).isEmpty());
    REQUIRE (controllers::setLane (clip, "pitchBend", flat ({ 0, 0, 0.5, 8191, 1, -9000 }), &um).isEmpty());
    CHECK (text (controllers::toJson (clip)["cc1"]) == text (flat ({ 0, 0, 1, 127, 2, 64 })));
    CHECK (text (controllers::toJson (clip)["pitchBend"]) == text (flat ({ 0, 0, 0.5, 8191, 1, -8192 })));

    // Replacing a lane leaves the others alone; an empty list clears it.
    um.beginNewTransaction();
    REQUIRE (controllers::setLane (clip, "cc1", flat ({ 3, 10 }), &um).isEmpty());
    CHECK (text (controllers::toJson (clip)["cc1"]) == text (flat ({ 3, 10 })));
    CHECK (controllers::toJson (clip)["pitchBend"].size() == 6);
    REQUIRE (um.undo());
    CHECK (text (controllers::toJson (clip)["cc1"]) == text (flat ({ 0, 0, 1, 127, 2, 64 })));
    REQUIRE (controllers::setLane (clip, "pitchBend", juce::Array<juce::var>(), &um).isEmpty());
    CHECK_FALSE (controllers::toJson (clip).hasProperty ("pitchBend"));

    // Refused, and nothing changed: a bad lane, an odd-length list, not a list.
    CHECK (controllers::setLane (clip, "cc200", flat ({ 0, 1 }), &um).isNotEmpty());
    CHECK (controllers::setLane (clip, "cc1", flat ({ 0, 1, 2 }), &um).isNotEmpty());
    CHECK (controllers::setLane (clip, "cc1", "nope", &um).isNotEmpty());
    CHECK (text (controllers::toJson (clip)["cc1"]) == text (flat ({ 0, 0, 1, 127, 2, 64 })));

    // What the clip plays: the CCs at their beats, in MIDI's 7 bits.
    REQUIRE (controllers::setLane (clip, "pitchBend", flat ({ 1, -4096 }), &um).isEmpty());
    const auto played = clip.getSequence().exportToPlaybackMidiSequence (clip, te::MidiList::TimeBase::beats, false);
    juce::StringArray events;
    for (auto* e : played)
    {
        if (e->message.isController())
            events.add ("cc" + juce::String (e->message.getControllerNumber()) + "=" + juce::String (e->message.getControllerValue())
                        + "@" + juce::String (e->message.getTimeStamp(), 2));
        else if (e->message.isPitchWheel())
            events.add ("bend=" + juce::String (e->message.getPitchWheelValue() - 8192) + "@" + juce::String (e->message.getTimeStamp(), 2));
    }
    CHECK (events.contains ("cc1=0@0.00"));
    CHECK (events.contains ("cc1=127@1.00"));
    CHECK (events.contains ("cc1=64@2.00"));
    CHECK (events.contains ("bend=-4096@1.00"));
}

TEST_CASE ("controller lanes: saved and opened; songs without any write none")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& clip = midiClip (*song);
    REQUIRE (controllers::setLane (clip, "cc64", flat ({ 0, 127, 2, 0 }), nullptr).isEmpty());
    REQUIRE (controllers::setLane (clip, "pitchBend", flat ({ 1.5, 2048 }), nullptr).isEmpty());
    // An event Label has no lane for (a program change) is kept by Tracktion, not shown.
    clip.getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (0.0), te::MidiControllerEvent::programChangeType, 5 << 7, nullptr);

    const auto json = juce::JSON::parse (juce::JSON::toString (format::write (song->getEdit(), temp.dir)));
    const auto& saved = json["tracks"][0]["clips"][0];
    CHECK (text (saved["controllers"]["cc64"]) == text (flat ({ 0, 127, 2, 0 })));
    CHECK (text (saved["controllers"]["pitchBend"]) == text (flat ({ 1.5, 2048 })));
    CHECK (saved["controllers"].getDynamicObject()->getProperties().size() == 2);

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), temp.dir, warnings).wasOk());
    auto clips = te::getAudioTracks (reopened->getEdit())[0]->getClips();
    REQUIRE (clips.size() == 1);
    auto* opened = dynamic_cast<te::MidiClip*> (clips[0]);
    REQUIRE (opened != nullptr);
    CHECK (text (controllers::toJson (*opened)) == text (saved["controllers"]));

    // Unknown lane names in a file are skipped.
    auto odd = juce::JSON::parse (juce::JSON::toString (json)); // a copy
    odd["tracks"][0]["clips"][0]["controllers"].getDynamicObject()->setProperty ("cc999", flat ({ 0, 1 }));
    auto lenient = Project::createUntitled (engine());
    REQUIRE (format::read (odd, lenient->getEdit(), temp.dir, warnings).wasOk());
    auto* lenientClip = dynamic_cast<te::MidiClip*> (te::getAudioTracks (lenient->getEdit())[0]->getClips()[0]);
    REQUIRE (lenientClip != nullptr);
    CHECK (text (controllers::toJson (*lenientClip)) == text (saved["controllers"]));

    // A clip without lanes writes no "controllers" (songs saved before stay byte-for-byte the same).
    auto plain = Project::createUntitled (engine());
    midiClip (*plain);
    const auto plainJson = format::write (plain->getEdit(), temp.dir);
    CHECK_FALSE (plainJson["tracks"][0]["clips"][0].hasProperty ("controllers"));
}
