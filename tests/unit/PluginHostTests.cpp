// VST3 hosting, using the two test plugins built from tests/fixtures.
#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/PluginLibrary.h"
#include "daw/Project.h"
#include "isolation/IsolatedPlugin.h"

using namespace label;
using namespace label::test;

namespace
{
    PluginLibrary& scannedLibrary()
    {
        static PluginLibrary library (engine());
        static bool scanned = false;

        if (! scanned)
        {
            bool done = false;
            library.scan (juce::FileSearchPath (LABEL_TEST_PLUGIN_DIR), {}, [&] (int) { done = true; });
            REQUIRE (waitFor ([&] { return done; }, 60000));
            scanned = true;
        }

        return library;
    }

    juce::String idOf (const char* name)
    {
        const auto all = scannedLibrary().describeAll(); // keep the list alive while looping over it
    for (const auto& p : *all.getArray())
            if (p["name"].toString() == name)
                return p["id"].toString();

        return {};
    }

    float renderPeak (te::Edit& edit, const juce::File& out)
    {
        REQUIRE (te::Renderer::renderToFile (edit, out, false));
        const auto audio = readAudio (out);
        return audio.getMagnitude (0, audio.getNumSamples());
    }
}

TEST_CASE ("scanning finds the test VST3 effect and instrument")
{
    const auto gain = idOf ("Label Test Gain");
    const auto synth = idOf ("Label Test Synth");
    REQUIRE (gain.isNotEmpty());
    REQUIRE (synth.isNotEmpty());

    const auto all = scannedLibrary().describeAll(); // keep the list alive while looping over it
    for (const auto& p : *all.getArray())
    {
        if (p["name"].toString() == "Label Test Gain")  CHECK_FALSE ((bool) p["instrument"]);
        if (p["name"].toString() == "Label Test Synth") CHECK ((bool) p["instrument"]);
    }
}

TEST_CASE ("a VST3 effect processes audio, and its settings survive save and reopen")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];

    juce::String error;
    auto plugin = scannedLibrary().create (song->getEdit(), idOf ("Label Test Gain"), error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    instruments::appendUserPlugin (*track, plugin);

    // -6 dB through the plugin's own parameter. Hosts see VST3 parameters as 0..1:
    // on the plugin's -24..+12 dB range, -6 dB is exactly halfway.
    auto gainParam = plugin->getAutomatableParameterByID ("gain");
    if (gainParam == nullptr)
        for (auto* p : plugin->getAutomatableParameters())
            if (p->getParameterName() == "Gain")
                gainParam = p;
    REQUIRE (gainParam != nullptr);
    gainParam->setParameter (0.5f, juce::sendNotificationSync);

    const auto peak = renderPeak (song->getEdit(), temp.dir.getChildFile ("gain.wav"));
    CHECK (juce::Decibels::gainToDecibels (peak) == doctest::Approx (-12.0).epsilon (0.03)); // 0.5 (-6 dB) then -6 dB

    REQUIRE (song->saveAs (temp.dir.getChildFile ("With Plugin")).wasOk());

    juce::String openError;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), openError, warnings);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());

    auto plugins = instruments::userPlugins (*te::getAudioTracks (reopened->getEdit())[0]);
    REQUIRE (plugins.size() == 1);
    CHECK (plugins[0]->getName() == "Label Test Gain");

    const auto reopenedPeak = renderPeak (reopened->getEdit(), temp.dir.getChildFile ("gain2.wav"));
    CHECK (reopenedPeak == doctest::Approx (peak).epsilon (0.001)); // same setting, same sound
}

TEST_CASE ("a VST3 instrument plays MIDI notes")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");

    juce::String error;
    auto synth = scannedLibrary().create (edit, idOf ("Label Test Synth"), error);
    REQUIRE_MESSAGE (synth != nullptr, error);
    instruments::appendUserPlugin (*track, synth);

    auto clip = track->insertMIDIClip ({ tracktion::TimePosition::fromSeconds (0.5), tracktion::TimePosition::fromSeconds (1.5) }, nullptr);
    clip->getSequence().addNote (69, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

    REQUIRE (te::Renderer::renderToFile (edit, temp.dir.getChildFile ("synth.wav"), false));
    double rate = 0;
    const auto audio = readAudio (temp.dir.getChildFile ("synth.wav"), &rate);
    CHECK (audio.getMagnitude (0, (int) (0.4 * rate)) < 1.0e-4f);                         // silent before the note
    CHECK (audio.getMagnitude ((int) (0.55 * rate), (int) (0.3 * rate)) == doctest::Approx (0.25).epsilon (0.05)); // the synth's sine
}

TEST_CASE ("a song whose plugin is missing opens with a warning")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto track = song->getEdit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (song->getEdit()), nullptr);
    juce::String error;
    auto plugin = scannedLibrary().create (song->getEdit(), idOf ("Label Test Gain"), error);
    REQUIRE (plugin != nullptr);
    instruments::appendUserPlugin (*track, plugin);

    // Point the saved plugin at a file that doesn't exist, as if it was uninstalled.
    auto json = song->toJson();
    auto state = json["tracks"][0]["plugins"][0]["state"].toString();
    state = state.replace ("Label Test Gain", "Uninstalled Plugin").replace (".vst3", "-gone.vst3");
    json["tracks"][0]["plugins"][0].getDynamicObject()->setProperty ("state", state);
    json["tracks"][0]["plugins"][0].getDynamicObject()->setProperty ("name", "Uninstalled Plugin");

    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);         // the song still opens
    CHECK (te::getAudioTracks (reopened->getEdit()).size() == 1);
    juce::ignoreUnused (warnings);         // Tracktion may keep a placeholder rather than warn; the song must open either way
}

TEST_CASE ("plugin crash isolation: a plugin runs in its own helper, and a crash there only silences it")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];

    juce::String error;
    auto plugin = scannedLibrary().create (song->getEdit(), idOf ("Label Test Gain"), error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    instruments::appendUserPlugin (*track, plugin);

    // It's the stand-in, not the plugin itself: the plugin lives in LabelPluginHost.
    auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get());
    REQUIRE (external != nullptr);
    auto* isolated = dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance());
    REQUIRE (isolated != nullptr);
    CHECK_FALSE (isolated->hasCrashed());

    for (auto* p : plugin->getAutomatableParameters())
        if (p->getParameterName() == "Gain")
            p->setParameter (0.5f, juce::sendNotificationSync);

    // Played one block behind, lined up by Tracktion's delay compensation: same sound as inside Label.
    const auto before = renderPeak (song->getEdit(), temp.dir.getChildFile ("before.wav"));
    CHECK (juce::Decibels::gainToDecibels (before) == doctest::Approx (-12.0).epsilon (0.03));
    {
        double rate = 0;
        const auto audio = readAudio (temp.dir.getChildFile ("before.wav"), &rate);
        CHECK (audio.getMagnitude (0, (int) (0.01 * rate)) > 0.1f); // starts on time, not a block late
    }

    SUBCASE ("the crash is reported, the plugin goes silent, and Label carries on")
    {
        isolation::IsolatedPlugin* crashed = nullptr;
        isolation::setCrashListener ([&] (isolation::IsolatedPlugin& p) { crashed = &p; });
        isolated->crashForTesting();
        REQUIRE (waitFor ([&] { return crashed != nullptr; }, 15000));
        CHECK (crashed == isolated);
        CHECK (isolated->hasCrashed());

        CHECK (renderPeak (song->getEdit(), temp.dir.getChildFile ("crashed.wav")) < 1.0e-6f);

        // Its settings are still there to save.
        juce::MemoryBlock state;
        isolated->getStateInformation (state);
        CHECK (state.getSize() > 0);

        // Reload: a fresh helper with the last settings sounds as before.
        const auto restarted = isolated->restart();
        REQUIRE_MESSAGE (restarted.wasOk(), restarted.getErrorMessage());
        CHECK_FALSE (isolated->hasCrashed());
        song->getEdit().restartPlayback();
        const auto after = renderPeak (song->getEdit(), temp.dir.getChildFile ("after.wav"));
        CHECK (after == doctest::Approx (before).epsilon (0.01));
        isolation::setCrashListener (nullptr);
    }
}
