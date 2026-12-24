// The built-in synth's choices that aren't parameters (daw/SynthSound).
#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/SynthSound.h"

using namespace label;
using namespace label::test;

TEST_CASE ("the synth's waves, filter and effects can be read and changed, with undo")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto plugin = instruments::create (edit, "bass");
    edit.getUndoManager().clearUndoHistory();

    auto now = synth::describe (*plugin);
    CHECK ((int) now["waves"][0] == te::Oscillator::saw);
    CHECK ((int) now["waves"][1] == te::Oscillator::square);
    CHECK ((int) now["waves"][2] == te::Oscillator::none);
    CHECK ((int) now["filter"] == 1);
    CHECK ((int) now["mode"] == 1);
    CHECK (! (bool) now["reverb"]);

    edit.getUndoManager().beginNewTransaction();
    CHECK (synth::set (*plugin, "wave1", 1).isEmpty());
    CHECK (synth::set (*plugin, "voices1", 40).isEmpty());
    CHECK (synth::set (*plugin, "slope", 24).isEmpty());
    now = synth::describe (*plugin);
    CHECK ((int) now["waves"][0] == te::Oscillator::sine);
    CHECK ((int) now["voices"][0] == 8); // the most there are
    CHECK ((int) now["slope"] == 24);

    edit.getUndoManager().undo();
    now = synth::describe (*plugin);
    CHECK ((int) now["waves"][0] == te::Oscillator::saw);
    CHECK ((int) now["voices"][0] == 1);
    CHECK ((int) now["slope"] == 12);
}

TEST_CASE ("a synth effect turned on can be heard: one with no level gets one, one with a level keeps it")
{
    auto song = Project::createUntitled (engine());
    auto plugin = instruments::create (song->getEdit(), "keys");
    auto mix = plugin->getAutomatableParameterByID ("reverbMix");
    REQUIRE (mix != nullptr);

    CHECK (synth::set (*plugin, "reverb", true).isEmpty());
    CHECK ((bool) synth::describe (*plugin)["reverb"]);
    CHECK (mix->getCurrentValue() == doctest::Approx (0.2f)); // the knob follows

    mix->setParameter (0.5f, juce::sendNotificationSync);
    CHECK (synth::set (*plugin, "reverb", false).isEmpty());
    CHECK (synth::set (*plugin, "reverb", true).isEmpty());
    CHECK (mix->getCurrentValue() == doctest::Approx (0.5f));
}

TEST_CASE ("the synth refuses what it hasn't, and other plugins have no synth settings")
{
    auto song = Project::createUntitled (engine());
    auto plugin = instruments::create (song->getEdit(), "keys");
    CHECK (synth::set (*plugin, "wave5", 1).isNotEmpty());
    CHECK (synth::set (*plugin, "", 1).isNotEmpty());
    CHECK (synth::set (*plugin, "colour", 1).isNotEmpty());
    CHECK (synth::set (*plugin, "wave1", "saw").isNotEmpty());

    auto drums = instruments::create (song->getEdit(), "drums");
    CHECK (synth::describe (*drums).isVoid());
    CHECK (synth::set (*drums, "wave1", 1).isNotEmpty());
}
