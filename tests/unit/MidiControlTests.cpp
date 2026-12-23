// MIDI control (daw/MidiControl): links from a keyboard's knobs to parameters. Moving one through
// the app (learning, undo, automation) is tests/e2e/midi-control-test.mjs.
#include "TestHelpers.h"
#include "daw/Automation.h"
#include "daw/Effects.h"
#include "daw/MidiCapture.h"
#include "daw/MidiControl.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::String linked (te::Edit& edit, te::AutomatableParameter& p)
    {
        juce::StringArray out;
        for (const auto& l : midicontrol::linksOf (edit))
            if (l.key == automation::keyOf (p))
                out.add (juce::String (l.channel) + "/" + juce::String (l.controller));
        return out.joinIntoString (" ");
    }
}

TEST_CASE ("MIDI control: a knob covers a parameter's whole range, its middle the middle")
{
    auto song = Project::createUntitled (engine());
    auto track = song->getEdit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (song->getEdit()), nullptr);
    auto& pan = *track->getVolumePlugin()->panParam;
    CHECK (midicontrol::valueFor (pan, 0) == doctest::Approx (-1.0));
    CHECK (midicontrol::valueFor (pan, 64) == doctest::Approx (0.0));
    CHECK (midicontrol::valueFor (pan, 127) == doctest::Approx (1.0));
    CHECK (midicontrol::valueFor (pan, 500) == doctest::Approx (1.0));
}

TEST_CASE ("MIDI control: links are one per parameter, undoable, and go with what they move")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& um = edit.getUndoManager();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto& volume = *track->getVolumePlugin()->volParam;
    auto& pan = *track->getVolumePlugin()->panParam;

    midicontrol::link (edit, automation::keyOf (volume), std::make_pair (1, 21), nullptr);
    midicontrol::link (edit, automation::keyOf (pan), std::make_pair (1, 21), nullptr); // one knob, two parameters
    um.beginNewTransaction();
    midicontrol::link (edit, automation::keyOf (volume), std::make_pair (3, 7), &um);
    CHECK (linked (edit, volume) == "3/7");
    CHECK (linked (edit, pan) == "1/21");
    um.undo();
    CHECK (linked (edit, volume) == "1/21");

    midicontrol::link (edit, automation::keyOf (volume), std::nullopt, nullptr);
    CHECK (linked (edit, volume).isEmpty());

    midicontrol::link (edit, automation::keyOf (volume), std::make_pair (1, 123), nullptr); // "all notes off"
    CHECK (linked (edit, volume).isEmpty());

    um.beginNewTransaction();
    edit.deleteTrack (track.get());
    CHECK (midicontrol::linksOf (edit).empty());
    um.undo();
    CHECK (midicontrol::linksOf (edit).size() == 1);
}

TEST_CASE ("MIDI control: links are saved with the song, for the master and effects too")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    auto reverb = edit.getPluginCache().createNewPlugin (te::ReverbPlugin::xmlTypeName, {});
    REQUIRE (reverb != nullptr);
    track->pluginList.insertPlugin (reverb, 0, nullptr);
    auto* wet = automation::parametersOf (*track).getLast();
    REQUIRE (wet != nullptr);

    midicontrol::link (edit, automation::keyOf (*track->getVolumePlugin()->volParam), std::make_pair (1, 7), nullptr);
    midicontrol::link (edit, automation::keyOf (*automation::masterParameters (edit)[0]), std::make_pair (2, 8), nullptr);
    midicontrol::link (edit, automation::keyOf (*wet), std::make_pair (16, 119), nullptr);

    const auto saved = song->toJson();
    juce::StringArray warnings;
    juce::String error;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &saved);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    CHECK (juce::JSON::toString (reopened->toJson(), true) == juce::JSON::toString (saved, true));
    CHECK (midicontrol::linksOf (reopened->getEdit()).size() == 3);

    auto* again = te::getAudioTracks (reopened->getEdit())[0];
    CHECK (linked (reopened->getEdit(), *again->getVolumePlugin()->volParam) == "1/7");
    CHECK (linked (reopened->getEdit(), *automation::masterParameters (reopened->getEdit())[0]) == "2/8");
    CHECK (linked (reopened->getEdit(), *automation::parametersOf (*again).getLast()) == "16/119");
}

TEST_CASE ("MIDI control: the recorder keeps where each control is now, and they aren't notes")
{
    midicapture::Recorder recorder;
    int told = 0;
    recorder.controllerMoved = [&] { ++told; };
    for (const auto& [channel, number, value] : { std::tuple (1, 7, 10), std::tuple (2, 7, 20), std::tuple (1, 7, 30) })
        recorder.handleIncomingMidiMessage (juce::MidiMessage::controllerEvent (channel, number, value), {});
    CHECK (told == 3);
    CHECK (recorder.events().empty());
    const auto moved = recorder.takeControllers();
    REQUIRE (moved.size() == 2);
    CHECK (moved[0].channel == 1);
    CHECK (moved[0].value == 30);
    CHECK (moved[1].value == 20);
    CHECK (recorder.takeControllers().empty());
}
