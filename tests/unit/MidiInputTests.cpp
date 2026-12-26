// MIDI input (daw/MidiInput): instrument tracks arm for MIDI through Tracktion's merged input, many
// at once; other tracks don't take MIDI; notes typed on the computer's keys reach the input.
// The test engine opens no devices, and Tracktion makes its merged input ("All MIDI Ins") only
// with them: without it, these check what doesn't need it (and that nothing breaks). The real
// path, from the header's arm button to a recorded clip, is tests/e2e/midi-input-test.mjs.
#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/MidiInput.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    te::MidiInputDevice* mergedInput()
    {
        for (auto& d : engine().getDeviceManager().getMidiInDevices())
            if (d != nullptr && d->getDeviceID() == "all_midi_in")
                return d.get();
        return nullptr;
    }

    te::AudioTrack& addTrack (te::Edit& edit, const char* kind, const char* name)
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        track->setName (name);
        instruments::setKind (*track, kind);
        if (juce::String (kind) == "instrument")
            instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));
        return *track;
    }

    /** Collects what the merged input sends on (as a track's recording would see it). */
    struct Listener final : juce::MidiKeyboardState::Listener
    {
        std::vector<std::pair<int, bool>> notes;
        void handleNoteOn (juce::MidiKeyboardState*, int, int note, float) override  { notes.emplace_back (note, true); }
        void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override { notes.emplace_back (note, false); }
    };
}

TEST_CASE ("MIDI input: instrument tracks arm for MIDI (several at once); audio and vocal tracks don't take it")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.getTransport().ensureContextAllocated();

    auto& keys = addTrack (edit, "instrument", "Keys");
    auto& bass = addTrack (edit, "instrument", "Bass");
    auto& audio = addTrack (edit, "audio", "Audio");

    CHECK (midiinput::takesMidi (keys));
    CHECK_FALSE (midiinput::takesMidi (audio));
    CHECK_FALSE (midiinput::isArmed (keys));

    midiinput::prepare (engine());

    CHECK_FALSE (midiinput::setArmed (audio, true));   // never through MIDI
    CHECK (midiinput::setArmed (audio, false));

    if (mergedInput() == nullptr)
    {
        CHECK_FALSE (midiinput::setArmed (keys, true));   // no input: says so, doesn't crash
        return;
    }

    REQUIRE (midiinput::setArmed (keys, true));
    REQUIRE (midiinput::setArmed (bass, true));
    CHECK (midiinput::isArmed (keys));
    CHECK (midiinput::isArmed (bass));   // layering: both play

    CHECK (midiinput::setArmed (keys, false));
    CHECK_FALSE (midiinput::isArmed (keys));
    CHECK (midiinput::isArmed (bass));

    CHECK (midiinput::setArmed (bass, false));
}

TEST_CASE ("MIDI input: typed notes go to the merged input, and all of them can be let go")
{
    midiinput::prepare (engine());
    auto* merged = mergedInput();

    if (merged == nullptr)
    {
        midiinput::playNote (engine(), 60, 0.8f);   // nowhere to go: ignored
        midiinput::releaseAll (engine());
        return;
    }
    CHECK (merged->isEnabled());

    Listener listener;
    merged->keyboardState.addListener (&listener);

    midiinput::playNote (engine(), 60, 0.8f);
    midiinput::playNote (engine(), 64, 0.5f);
    CHECK (merged->keyboardState.isNoteOn (1, 60));
    midiinput::playNote (engine(), 60, 0.0f);
    CHECK_FALSE (merged->keyboardState.isNoteOn (1, 60));
    midiinput::playNote (engine(), 200, 1.0f);   // not a note: ignored
    midiinput::releaseAll (engine());
    CHECK_FALSE (merged->keyboardState.isNoteOn (1, 64));

    merged->keyboardState.removeListener (&listener);
    REQUIRE (listener.notes.size() >= 4);
    CHECK (listener.notes[0] == std::pair (60, true));
    CHECK (listener.notes[1] == std::pair (64, true));
    CHECK (listener.notes[2] == std::pair (60, false));
}

TEST_CASE ("MIDI input: quantize grids by name, and snapping to them")
{
    CHECK (juce::String (midiinput::gridFor ("1/16").tracktion) == "1/4 beat");   // a quarter of a beat
    CHECK (midiinput::gridFor ("1/8t").beats == doctest::Approx (1.0 / 3.0));
    CHECK (juce::String (midiinput::gridFor ("nonsense").name) == "off");
    CHECK (midiinput::grids().size() == 6);

    CHECK (midiinput::snap (2.3, midiinput::gridFor ("off")) == doctest::Approx (2.3));
    CHECK (midiinput::snap (2.3, midiinput::gridFor ("1/4")) == doctest::Approx (2.0));
    CHECK (midiinput::snap (2.6, midiinput::gridFor ("1/4")) == doctest::Approx (3.0));
    CHECK (midiinput::snap (2.3, midiinput::gridFor ("1/8")) == doctest::Approx (2.5));
    CHECK (midiinput::snap (2.3, midiinput::gridFor ("1/8t")) == doctest::Approx (7.0 / 3.0));
    CHECK (midiinput::snap (0.1, midiinput::gridFor ("1/16")) == doctest::Approx (0.0));

    // Every grid divides a beat, so a snapped start never falls before the beat it was played in.
    for (const auto& g : midiinput::grids())
        if (g.beats > 0)
            CHECK (std::fmod (1.0, g.beats) == doctest::Approx (0.0).epsilon (1e-9));
}

TEST_CASE ("MIDI input: setting a grid without a merged input does nothing (and doesn't crash)")
{
    midiinput::setQuantise (engine(), "1/16");
    midiinput::setQuantise (engine(), "off");
}

TEST_CASE ("MIDI input: key touch shapes a keyboard's velocities before anything hears them")
{
    using midiinput::touched;

    CHECK (touched (0.5f, {}) == doctest::Approx (0.5f));
    CHECK (touched (0.5f, { "light", 100 }) > 0.6f);
    CHECK (touched (0.5f, { "heavy", 100 }) < 0.4f);
    CHECK (touched (0.02f, { "fixed", 90 }) == doctest::Approx (90.0f / 127.0f));

    for (const auto* curve : { "played", "light", "heavy" })
    {
        CHECK (touched (1.0f, { curve, 100 }) == doctest::Approx (1.0f));
        CHECK (touched (1.0f / 127.0f, { curve, 100 }) >= 1.0f / 127.0f); // the softest key still sounds
        CHECK (touched (0.0f, { curve, 100 }) == 0.0f);                   // a note off stays one
    }

    CHECK (midiinput::checked ({ "wrong", 400 }).curve == "played");
    CHECK (midiinput::checked ({ "fixed", 400 }).fixed == 127);

    // Through a keyboard's own device, as its driver delivers notes (nothing is opened).
    struct Heard final : te::PhysicalMidiInputDevice::Listener
    {
        void handleIncomingMidiMessage (const juce::MidiMessage& m) override    { velocities.push_back (m.isNoteOn() ? m.getVelocity() : 0); }
        std::vector<int> velocities;
    } heard;

    te::PhysicalMidiInputDevice keyboard (engine(), { "Label test keyboard", "label-test-keyboard" });
    keyboard.addListener (&heard);

    const auto play = [&] (int velocity)
    {
        const auto source = keyboard.getMPESourceID();
        keyboard.handleIncomingMidiMessage (juce::MidiMessage::noteOn (1, 60, (juce::uint8) velocity), source);
        keyboard.handleIncomingMidiMessage (juce::MidiMessage::noteOff (1, 60), source);
    };

    play (40);
    midiinput::setTouch ({ "fixed", 90 });
    play (40);
    midiinput::setTouch ({ "light", 90 });
    play (40);
    midiinput::setTouch ({});
    play (40);
    keyboard.removeListener (&heard);

    REQUIRE (heard.velocities.size() == 8);
    CHECK (heard.velocities[0] == 40);
    CHECK (heard.velocities[2] == 90);
    CHECK (heard.velocities[4] > 55);
    CHECK (heard.velocities[6] == 40);
    CHECK (heard.velocities[7] == 0);
}

TEST_CASE ("MIDI input: a keyboard that can't be opened stays on and waits; one turned off doesn't")
{
    te::PhysicalMidiInputDevice keyboard (engine(), { "Test Keyboard", "no such port" });
    REQUIRE (keyboard.isEnabled());
    CHECK (keyboard.openDevice().isNotEmpty());
    CHECK_FALSE (keyboard.isOpen());
    CHECK (keyboard.isEnabled());
    CHECK (midiinput::isWaiting (keyboard));

    keyboard.setEnabled (false);
    CHECK_FALSE (midiinput::isWaiting (keyboard));
    keyboard.setEnabled (true); // (kept with the device settings)
}

TEST_CASE ("MIDI input: a keyboard another program has is said once, and again when it's ready")
{
    midiinput::PortWatch watch;
    CHECK (watch.update ({}, { "a" }).taken.isEmpty());

    auto news = watch.update ({ { "a", "Keys" } }, {});
    CHECK (news.taken == juce::StringArray { "Keys" });
    CHECK (news.ready.isEmpty());

    news = watch.update ({ { "a", "Keys" } }, {});
    CHECK (news.taken.isEmpty()); // still waiting: no news

    news = watch.update ({}, { "a" });
    CHECK (news.taken.isEmpty());
    CHECK (news.ready == juce::StringArray { "Keys" });
    CHECK (watch.update ({}, { "a" }).ready.isEmpty());

    // Unplugged, or turned off, while it waits: nothing became ready.
    watch.update ({ { "b", "Pads" } }, { "a" });
    CHECK (watch.update ({}, { "a" }).ready.isEmpty());
}
