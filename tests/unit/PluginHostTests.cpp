// Plugin hosting (VST3 and CLAP, and Audio Units on macOS), using the test plugins built from tests/fixtures.
#include "TestHelpers.h"
#include "daw/AppFolders.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
#include "daw/Instruments.h"
#include "daw/MidiControl.h"
#include "daw/PluginLibrary.h"
#include "daw/Project.h"
#include "clap/ClapFormat.h"
#include "isolation/IsolatedPlugin.h"

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
#else
 #include <cerrno>
 #include <signal.h>
#endif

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
            library.scan (juce::FileSearchPath (LABEL_TEST_PLUGIN_DIR), {}, [&] (int, const auto&) { done = true; });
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

TEST_CASE ("an instrument's further outputs are heard on its track, in a helper and inside Label")
{
    const juce::ScopeGuard helpersAgain { [] { setRunsInside (nullptr); } };
    for (const bool inHelper : { true, false })
    {
        CAPTURE (inHelper);
        setRunsInside ([inHelper] (const juce::PluginDescription&) { return ! inHelper; });
        TempFolder temp;
        auto song = Project::createUntitled (engine());
        auto& edit = song->getEdit();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        instruments::setKind (*track, "instrument");

        juce::String error;
        auto drums = scannedLibrary().create (edit, idOf ("Label Test Drums"), error);
        REQUIRE_MESSAGE (drums != nullptr, error);
        instruments::appendUserPlugin (*track, drums);

        auto clip = track->insertMIDIClip ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
        const int notes[] = { 36, 38, 37 }; // the main output, the snare's and the rim's, a beat (0.5 s) each
        for (int i = 0; i < 3; ++i)
            clip->getSequence().addNote (notes[i], tracktion::BeatPosition::fromBeats (i), tracktion::BeatDuration::fromBeats (0.9), 100, 0, nullptr);

        const auto out = temp.dir.getChildFile ("drums.wav");
        REQUIRE (te::Renderer::renderToFile (edit, out, false));
        double rate = 0;
        const auto audio = readAudio (out, &rate);
        for (int i = 0; i < 3; ++i)
        {
            CAPTURE (notes[i]);
            for (int ch = 0; ch < juce::jmin (2, audio.getNumChannels()); ++ch)
                CHECK (audio.getMagnitude (ch, (int) ((0.5 * i + 0.1) * rate), (int) (0.3 * rate)) == doctest::Approx (0.25).epsilon (0.05));
        }
    }
}

TEST_CASE ("a mono effect with a sidechain input gets both sides of the track, and nothing in its sidechain")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];

    juce::String error;
    auto effect = scannedLibrary().create (song->getEdit(), idOf ("Label Test Key"), error);
    REQUIRE_MESSAGE (effect != nullptr, error);
    instruments::appendUserPlugin (*track, effect);
    CHECK (renderPeak (song->getEdit(), temp.dir.getChildFile ("key.wav")) == doctest::Approx (0.5).epsilon (0.03));
}

TEST_CASE ("MIDI a protected plugin sends out reaches the next plugin on the track")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");

    juce::String error;
    auto octave = scannedLibrary().create (edit, idOf ("Label Test Octave"), error);
    REQUIRE_MESSAGE (octave != nullptr, error);
    auto synth = scannedLibrary().create (edit, idOf ("Label Test Synth"), error);
    REQUIRE_MESSAGE (synth != nullptr, error);
    instruments::appendUserPlugin (*track, octave);
    instruments::appendUserPlugin (*track, synth);

    // Both run in helpers: the notes go out of one helper, through Label, into the other.
    auto* external = dynamic_cast<te::ExternalPlugin*> (octave.get());
    REQUIRE (external != nullptr);
    REQUIRE (dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()) != nullptr);
    CHECK (external->getAudioPluginInstance()->producesMidi());

    auto clip = track->insertMIDIClip ({ tracktion::TimePosition::fromSeconds (0.5), tracktion::TimePosition::fromSeconds (1.5) }, nullptr);
    clip->getSequence().addNote (69, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

    REQUIRE (te::Renderer::renderToFile (edit, temp.dir.getChildFile ("octave.wav"), false));
    double rate = 0;
    const auto audio = readAudio (temp.dir.getChildFile ("octave.wav"), &rate);
    const auto from = (int) (0.6 * rate), length = (int) (0.3 * rate);
    REQUIRE (audio.getMagnitude (from, length) == doctest::Approx (0.25).epsilon (0.05)); // the synth plays

    // A4 (440 Hz) came out as A5: count the rising zero crossings.
    int crossings = 0;
    const auto* s = audio.getReadPointer (0);
    for (int i = from + 1; i < from + length; ++i)
        if (s[i - 1] < 0.0f && s[i] >= 0.0f)
            ++crossings;

    CHECK (crossings / (length / rate) == doctest::Approx (880.0).epsilon (0.02));
}

namespace
{
    /** The song as it is where the first track's plugin isn't installed, or back again. Tracktion
        finds a plugin by its ids too, so another name and file alone still open the real one. */
    juce::var withPluginMissing (const juce::var& song, bool missing)
    {
        auto copy = juce::JSON::parse (juce::JSON::toString (song));
        auto* p = copy["tracks"][0]["plugins"][0].getDynamicObject();
        auto state = juce::parseXML (p->getProperty ("state").toString());
        REQUIRE (state != nullptr);

        for (const auto* id : { "uid", "uniqueId" })
            if (const auto now = state->getStringAttribute (id).getHexValue32(); now != 0)
                state->setAttribute (id, juce::String::toHexString (now ^ 0x5a5a5a5a)); // twice: as it was

        auto text = state->toString (juce::XmlElement::TextFormat().singleLine());
        for (const auto& [here, gone] : { std::pair ("Label Test Gain", "Uninstalled Plugin"), std::pair (".vst3", "-gone.vst3") })
            text = missing ? text.replace (here, gone) : text.replace (gone, here);

        p->setProperty ("state", text);
        p->setProperty ("name", missing ? "Uninstalled Plugin" : "Label Test Gain");
        return copy;
    }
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
    const auto json = withPluginMissing (song->toJson(), true);

    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);         // the song still opens
    CHECK (te::getAudioTracks (reopened->getEdit()).size() == 1);
    CHECK (warnings.joinIntoString ("\n").contains ("Uninstalled Plugin"));
}

TEST_CASE ("a song saved while a plugin is missing keeps its settings, automation and MIDI controls for when it's back")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    juce::String error;
    auto plugin = scannedLibrary().create (edit, idOf ("Label Test Gain"), error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    instruments::appendUserPlugin (*track, plugin);

    te::AutomatableParameter* gain = nullptr;
    for (auto* p : plugin->getAutomatableParameters())
        if (p->getParameterName() == "Gain")
            gain = p;
    REQUIRE (gain != nullptr);
    const auto points = juce::JSON::parse ("[0, 0.25, 0, 2, 0.75, 0]");
    automation::setPoints (*gain, points, nullptr);
    automation::setShown (*track, automation::keyOf (*gain), true);
    midicontrol::link (edit, automation::keyOf (*gain), std::make_pair (1, 74), nullptr);

    const auto saved = song->toJson();
    const auto textOf = [] (const juce::var& v) { return juce::JSON::toString (v, true); };
    const auto lanesOf = [&] (const juce::var& json) { return textOf (json["tracks"][0]["automation"]); };
    const auto controlsOf = [&] (const juce::var& json) { return textOf (json["tracks"][0]["midiControls"]); };
    REQUIRE (saved["tracks"][0]["automation"]["lanes"].size() == 1);
    REQUIRE (saved["tracks"][0]["midiControls"].size() == 1);

    const auto away = withPluginMissing (saved, true);

    juce::StringArray warnings;
    auto without = Project::open (engine(), song->getBundle(), error, warnings, &away);
    REQUIRE (without != nullptr);
    auto* placeholder = instruments::userPlugins (*te::getAudioTracks (without->getEdit())[0])[0];
    REQUIRE (placeholder != nullptr);
    REQUIRE (automation::isolatedOf (*placeholder) == nullptr); // it really is missing
    auto resaved = without->toJson();
    CHECK (lanesOf (resaved) == lanesOf (saved));
    CHECK (controlsOf (resaved) == controlsOf (saved));

    // Another effect put before it: the lane still names the right one.
    {
        auto first = without->getEdit().getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {});
        te::getAudioTracks (without->getEdit())[0]->pluginList.insertPlugin (first, 0, nullptr);
        const auto moved = without->toJson();
        CHECK ((int) moved["tracks"][0]["automation"]["lanes"][0]["plugin"] == 1);
        CHECK ((int) moved["tracks"][0]["midiControls"][0]["plugin"] == 1);
    }

    // Back on a computer that has it: as it was.
    const auto home = withPluginMissing (resaved, false);
    warnings.clear();
    auto again = Project::open (engine(), song->getBundle(), error, warnings, &home);
    REQUIRE (again != nullptr);
    CHECK (warnings.isEmpty());
    const auto back = again->toJson();
    CHECK (lanesOf (back) == lanesOf (saved));
    CHECK (controlsOf (back) == controlsOf (saved));
    CHECK_FALSE (textOf (back).contains ("labelKept")); // nothing left over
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

    // The helper says how much of a block's time the plugin takes (the status bar's list).
    CHECK (isolated->load() > 0.0f);
    CHECK (isolated->load() < 1.0f);

    SUBCASE ("infinite samples it sends back are silence: they'd stay in the next effect's filters")
    {
        isolated->setNonRealtime (true); // waits for the helper, so each block comes back
        isolated->prepareToPlay (48000.0, 256);
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        auto heard = 0.0f;

        for (int block = 0; block < 8; ++block)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i)
                    buffer.setSample (ch, i, i == 100 ? std::numeric_limits<float>::infinity() : 0.5f);

            isolated->processBlock (buffer, midi);

            for (int i = 0; i < 256; ++i)
                REQUIRE (std::isfinite (buffer.getSample (0, i)));

            heard = juce::jmax (heard, buffer.getMagnitude (0, 256));
        }

        CHECK (heard > 0.1f); // the rest of the sound came through
        isolated->setNonRealtime (false);
    }

    SUBCASE ("the crash is reported, the plugin goes silent, and Label carries on")
    {
        isolation::IsolatedPlugin* crashed = nullptr;
        isolation::setCrashListener ([&] (isolation::IsolatedPlugin& p) { crashed = &p; });
        isolated->crashForTesting();
        REQUIRE (waitFor ([&] { return crashed != nullptr; }, 15000));
        CHECK (crashed == isolated);
        CHECK (isolated->hasCrashed());
        CHECK (isolated->load() == 0.0f);

        // The helper left a note saying why, in the tests' own folder (LABEL_CRASH_FOLDER), not
        // the user's.
        const juce::File notes (juce::SystemStats::getEnvironmentVariable ("LABEL_CRASH_FOLDER", {}));
        CHECK (notes.isAChildOf (localDataFolder()));
        CHECK (waitFor ([&] { return notes.getNumberOfChildFiles (juce::File::findFiles, "plugin-helper-*.txt") > 0; }, 5000));

       #if JUCE_WINDOWS
        // What went wrong, and where: as program + place, which needs no symbols, from the crash itself.
        const auto note = notes.findChildFiles (juce::File::findFiles, false, "plugin-helper-*.txt").getLast().loadFileAsString();
        INFO (note);
        CHECK (note.startsWith ("LabelPluginHost " LABEL_PRODUCT_VERSION " (build "));
        CHECK (note.contains ("access violation (0xc0000005), writing 0x0"));
        CHECK (note.contains ("\n0: LabelPluginHost.exe + 0x"));
        CHECK (note.contains ("\n1: LabelPluginHost.exe + 0x")); // and what called it (an optimised build has fewer steps)
       #endif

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

TEST_CASE ("a plugin that is quiet for a while, on a busy PC, isn't taken for a crash")
{
    const auto description = scannedLibrary().find (idOf ("Label Test Gain"));
    REQUIRE (description.has_value());
    juce::String error;
    auto plugin = isolation::IsolatedPlugin::create (*description, 48000.0, 256, error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    const auto pid = plugin->helperProcessId();
    REQUIRE (pid > 0);

    // The helper gets no processor time at all for longer than the 5 s that used to be allowed.
   #if JUCE_WINDOWS
    const auto process = OpenProcess (PROCESS_SUSPEND_RESUME, FALSE, (DWORD) pid);
    REQUIRE (process != nullptr);
    using Call = LONG (NTAPI*) (HANDLE);
    const auto ntdll = GetModuleHandleW (L"ntdll.dll");
    const auto suspend = (Call) (void*) GetProcAddress (ntdll, "NtSuspendProcess"), resume = (Call) (void*) GetProcAddress (ntdll, "NtResumeProcess");
    REQUIRE ((suspend != nullptr && resume != nullptr));
    suspend (process);
   #else
    ::kill (pid, SIGSTOP);
   #endif

    const auto gaveUp = waitFor ([&] { return plugin->hasCrashed(); }, 9000);

   #if JUCE_WINDOWS
    resume (process);
    CloseHandle (process);
   #else
    ::kill (pid, SIGCONT);
   #endif

    CHECK_FALSE (gaveUp);

    // And it goes on as if nothing had happened.
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    CHECK (state.getSize() > 0);
    CHECK_FALSE (plugin->hasCrashed());

    // A real crash is still told at once, not after the long silence.
    plugin->crashForTesting();
    CHECK (waitFor ([&] { return plugin->hasCrashed(); }, 20000)); // a debug helper takes ~5 s to end
}

#if ! JUCE_WINDOWS
TEST_CASE ("macOS and Linux: a plugin helper that ended is collected, not left as a zombie")
{
    // An ended child stays in the process table (<defunct>) until its parent collects it; JUCE
    // never does (#66). kill (pid, 0) still finds a zombie: only a collected process is gone.
    const auto gone = [] (int pid) { return ::kill (pid, 0) == -1 && errno == ESRCH; };
    const auto description = scannedLibrary().find (idOf ("Label Test Gain"));
    REQUIRE (description.has_value());
    juce::String error;

    // Let go of: told to quit, and collected.
    {
        auto plugin = isolation::IsolatedPlugin::create (*description, 48000.0, 256, error);
        REQUIRE_MESSAGE (plugin != nullptr, error);
        const auto pid = plugin->helperProcessId();
        REQUIRE (pid > 0);
        CHECK_FALSE (gone (pid));
        plugin.reset();
        CHECK (waitFor ([&] { return gone (pid); }, 10000));
    }

    // Crashed: collected while its plugin is still in the song (as when it's killed by hand).
    {
        auto plugin = isolation::IsolatedPlugin::create (*description, 48000.0, 256, error);
        REQUIRE_MESSAGE (plugin != nullptr, error);
        const auto pid = plugin->helperProcessId();
        REQUIRE (pid > 0);
        plugin->crashForTesting();
        CHECK (waitFor ([&] { return plugin->hasCrashed(); }, 15000));
        CHECK (waitFor ([&] { return gone (pid); }, 15000));
    }
}
#endif

TEST_CASE ("scanning in a helper: a plugin that crashes or hangs while being checked is skipped, Label carries on")
{
    auto& list = engine().getPluginManager().knownPluginList;
    list.clearBlacklistedFiles();

    PluginLibrary library (engine());
    // Scan only this build's copy: MSVC puts each configuration in its own folder under
    // _artefacts, and a Release build next to a Debug one would otherwise be found twice.
   #if JUCE_WINDOWS
    #if defined (NDEBUG)
     const juce::String config ("Release");
    #else
     const juce::String config ("Debug");
    #endif
   #else
    const juce::String config;
   #endif
    const juce::File misbehaving (LABEL_MISBEHAVING_PLUGIN_DIR);
    const auto folder = [&] (const char* plugin)
    {
        const auto artefacts = misbehaving.getChildFile (plugin);
        const auto own = artefacts.getChildFile (config);
        return juce::FileSearchPath ((config.isNotEmpty() && own.isDirectory() ? own : artefacts).getFullPathName());
    };
    const auto crashing = folder ("LabelTestCrash_artefacts");
    const auto hanging = folder ("LabelTestHang_artefacts");

    const auto scan = [&] (const juce::FileSearchPath& folders, bool retry)
    {
        bool done = false;
        std::vector<PluginLibrary::Skipped> skipped;
        library.scan (folders, {}, [&] (int, const std::vector<PluginLibrary::Skipped>& s) { skipped = s; done = true; }, retry);
        REQUIRE (waitFor ([&] { return done; }, 120000));
        CHECK_FALSE (library.isScanning());
        return skipped;
    };

    // A crash ends the helper; a fresh one tries once more (the crash could have been left
    // behind by the file before), then the file is skipped.
    auto started = juce::Time::getMillisecondCounter();
    auto skipped = scan (crashing, false);
    MESSAGE ("crash detected twice in " << (int) (juce::Time::getMillisecondCounter() - started) << " ms");
    REQUIRE (skipped.size() == 1);
    CHECK (skipped[0].reason == "Label Test Crash crashed while being checked.");

    for (const auto& d : list.getTypes())
        CHECK_FALSE (d.name.startsWith ("Label Test Crash"));

    // A hang is given up on after the timeout (and its helper ended).
    library.setScanTimeout (3000);
    skipped = scan (hanging, false);
    REQUIRE (skipped.size() == 1);
    CHECK (skipped[0].reason == "Label Test Hang didn't finish loading within 3 seconds.");

    CHECK (list.getBlacklistedFiles().size() == 2);
    CHECK (library.describeSkipped().size() == 2);

    // Next time they're skipped without being checked again (no waiting on the hang).
    started = juce::Time::getMillisecondCounter();
    CHECK (scan (hanging, false).empty());
    CHECK (juce::Time::getMillisecondCounter() - started < 2000);

    // Try Again checks them once more.
    CHECK (scan (hanging, true).size() == 1);

    SUBCASE ("a scan can be stopped while a plugin hangs, without blaming it")
    {
        list.clearBlacklistedFiles();
        library.setScanTimeout (60000);
        bool done = false;
        library.scan (hanging, {}, [&] (int, const auto&) { done = true; });
        juce::Thread::sleep (1500);
        const auto stopAt = juce::Time::getMillisecondCounter();
        library.cancelScan();
        REQUIRE (waitFor ([&] { return done; }, 10000));
        CHECK (juce::Time::getMillisecondCounter() - stopAt < 5000);
        CHECK (list.getBlacklistedFiles().isEmpty());
    }

    list.clearBlacklistedFiles();

    // No helper is left behind (a hung one ends itself once Label lets go of it).
    juce::Thread::sleep (4500);
    juce::ChildProcess tasks;
    if (tasks.start ("tasklist /FI \"IMAGENAME eq LabelPluginHost.exe\" /NH"))
        CHECK_FALSE (tasks.readAllProcessOutput().contains ("LabelPluginHost"));
}

//==============================================================================
// CLAP, with "Label Test CLAP" from tests/fixtures/clap (three plugins in one file).

namespace
{
    te::Plugin::Ptr addPlugin (te::AudioTrack& track, const char* name)
    {
        juce::String error;
        auto plugin = scannedLibrary().create (track.edit, idOf (name), error);
        REQUIRE_MESSAGE (plugin != nullptr, error);
        instruments::appendUserPlugin (track, plugin);
        return plugin;
    }

    bool runsInHelper (te::Plugin& plugin)
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin);
        return external != nullptr && dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()) != nullptr;
    }

    /** Frequency of the first channel over [from, from + length), by rising zero crossings. */
    double frequencyOf (const juce::AudioBuffer<float>& audio, int from, int length, double rate)
    {
        int crossings = 0;
        const auto* s = audio.getReadPointer (0);
        for (int i = from + 1; i < from + length; ++i)
            if (s[i - 1] < 0.0f && s[i] >= 0.0f)
                ++crossings;
        return crossings / (length / rate);
    }
}

TEST_CASE ("CLAP: scanning finds every plugin in a .clap file")
{
    int found = 0;
    const auto all = scannedLibrary().describeAll();

    for (const auto& p : *all.getArray())
    {
        const auto name = p["name"].toString();

        if (! name.startsWith ("Label Test CLAP"))
            continue;

        ++found;
        CHECK (p["format"].toString() == "CLAP");
        CHECK (p["vendor"].toString() == "Label Tests");
        CHECK ((bool) p["instrument"] == (name == "Label Test CLAP Synth"));
    }

    CHECK (found == 3);
}

TEST_CASE ("CLAP: an effect runs in a helper, its parameter and settings survive save and reopen")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];

    auto plugin = addPlugin (*track, "Label Test CLAP Gain");
    CHECK (runsInHelper (*plugin));

    te::AutomatableParameter* gain = nullptr;
    for (auto* p : plugin->getAutomatableParameters())
        if (p->getParameterName() == "Gain")
            gain = p;
    REQUIRE (gain != nullptr);

    // CLAP values are plain (-24..+12 dB here); hosts see 0..1, so halfway is -6 dB. The text
    // comes from the plugin itself.
    gain->setParameter (0.5f, juce::sendNotificationSync);
    CHECK (gain->getCurrentValueAsString() == "-6.0 dB");

    const auto peak = renderPeak (song->getEdit(), temp.dir.getChildFile ("gain.wav"));
    CHECK (juce::Decibels::gainToDecibels (peak) == doctest::Approx (-12.0).epsilon (0.03)); // 0.5 (-6 dB) then -6 dB

    REQUIRE (song->saveAs (temp.dir.getChildFile ("With CLAP")).wasOk());

    juce::String openError;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), openError, warnings);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());

    auto plugins = instruments::userPlugins (*te::getAudioTracks (reopened->getEdit())[0]);
    REQUIRE (plugins.size() == 1);
    CHECK (plugins[0]->getName() == "Label Test CLAP Gain");
    CHECK (renderPeak (reopened->getEdit(), temp.dir.getChildFile ("gain2.wav")) == doctest::Approx (peak).epsilon (0.001));
}

TEST_CASE ("CLAP: an instrument plays notes, and a note effect's notes reach it")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");

    SUBCASE ("the synth alone plays A4")
    {
        addPlugin (*track, "Label Test CLAP Synth");
    }

    SUBCASE ("the octave effect before it: A5")
    {
        auto octave = addPlugin (*track, "Label Test CLAP Octave");
        CHECK (runsInHelper (*octave));
        addPlugin (*track, "Label Test CLAP Synth");
    }

    const auto shifted = instruments::userPlugins (*track).size() == 2;

    auto clip = track->insertMIDIClip ({ tracktion::TimePosition::fromSeconds (0.5), tracktion::TimePosition::fromSeconds (1.5) }, nullptr);
    clip->getSequence().addNote (69, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

    REQUIRE (te::Renderer::renderToFile (edit, temp.dir.getChildFile ("clap.wav"), false));
    double rate = 0;
    const auto audio = readAudio (temp.dir.getChildFile ("clap.wav"), &rate);
    CHECK (audio.getMagnitude (0, (int) (0.4 * rate)) < 1.0e-4f);           // silent before the note
    const auto from = (int) (0.6 * rate), length = (int) (0.3 * rate);
    REQUIRE (audio.getMagnitude (from, length) == doctest::Approx (0.25).epsilon (0.05));
    CHECK (frequencyOf (audio, from, length, rate) == doctest::Approx (shifted ? 880.0 : 440.0).epsilon (0.02));
}

TEST_CASE ("CLAP: inside Label too (the Run inside Label switch)")
{
    // Straight through the format, as Tracktion does for a plugin set to run inside Label.
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<label::clap::ClapPluginFormat>());

    juce::OwnedArray<juce::PluginDescription> found;
    const auto file = juce::File (LABEL_TEST_PLUGIN_DIR).getChildFile ("LabelTestClap").getChildFile ("Label Test CLAP.clap");
    formats.getFormat (0)->findAllTypesForFile (found, file.getFullPathName());
    REQUIRE (found.size() == 3);

    const juce::PluginDescription* gainDescription = nullptr;
    for (auto* d : found)
        if (d->name == "Label Test CLAP Gain")
            gainDescription = d;
    REQUIRE (gainDescription != nullptr);

    juce::String error;
    auto gain = formats.createPluginInstance (*gainDescription, 48000.0, 512, error);
    REQUIRE_MESSAGE (gain != nullptr, error);
    CHECK (gain->getTotalNumInputChannels() == 2);
    CHECK (gain->getTotalNumOutputChannels() == 2);
    REQUIRE (gain->getParameters().size() == 1);

    auto* param = gain->getParameters()[0];
    param->setValueNotifyingHost (1.0f); // +12 dB
    CHECK (param->getText (param->getValue(), 32) == "12.0 dB");

    gain->prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buffer (2, 512);
    juce::MidiBuffer midi;
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), 0.1f, 512);
    gain->processBlock (buffer, midi);
    CHECK (buffer.getSample (1, 100) == doctest::Approx (0.1f * juce::Decibels::decibelsToGain (12.0f)).epsilon (0.001));

    // Its state carries the setting into a fresh instance.
    juce::MemoryBlock state;
    gain->getStateInformation (state);
    gain->releaseResources();

    auto again = formats.createPluginInstance (*gainDescription, 48000.0, 512, error);
    REQUIRE (again != nullptr);
    again->setStateInformation (state.getData(), (int) state.getSize());
    CHECK (again->getParameters()[0]->getValue() == doctest::Approx (1.0f));
}

#if JUCE_MAC
TEST_CASE ("Audio Units (macOS): Apple's high-pass runs in a helper, filters a low tone, and survives save and reopen")
{
    // AUHipass ships with every Mac, so this needs nothing installed. Its cutoff starts far above
    // 220 Hz: the tone comes out much quieter.
    const auto hipass = idOf ("AUHipass");
    REQUIRE_MESSAGE (hipass.isNotEmpty(), "Apple's AUHipass wasn't found by the scan");

    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];
    const auto dry = renderPeak (song->getEdit(), temp.dir.getChildFile ("dry.wav"));

    juce::String error;
    auto plugin = scannedLibrary().create (song->getEdit(), hipass, error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    instruments::appendUserPlugin (*track, plugin);

    auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get());
    REQUIRE (external != nullptr);
    CHECK (dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()) != nullptr); // in LabelPluginHost

    const auto filtered = renderPeak (song->getEdit(), temp.dir.getChildFile ("filtered.wav"));
    CHECK (juce::Decibels::gainToDecibels (filtered / dry) < -20.0f);

    REQUIRE (song->saveAs (temp.dir.getChildFile ("With AU")).wasOk());

    juce::String openError;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), openError, warnings);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());

    auto plugins = instruments::userPlugins (*te::getAudioTracks (reopened->getEdit())[0]);
    REQUIRE (plugins.size() == 1);
    CHECK (plugins[0]->getName() == "AUHipass");
    CHECK (renderPeak (reopened->getEdit(), temp.dir.getChildFile ("filtered2.wav")) == doctest::Approx (filtered).epsilon (0.01));
}
#endif

TEST_CASE ("latency compensation lines a plugin's delay up, in a helper and inside Label")
{
    // Mixing step 9: two tracks play the same tone, the second with its polarity flipped. Summed
    // they cancel only if both arrive at the same sample. The test delay plugin holds its sound
    // back 300 samples and says so; in a helper it is a block later still (the helper runs a block
    // behind). A 220 Hz tone at 0.5 off by even one sample leaves a peak of ~0.014; off by the
    // plugin's 300 samples, ~0.92.
    const auto delayId = idOf ("Label Test Delay");
    REQUIRE (delayId.isNotEmpty());

    enum class Where { nowhere, helper, inside };
    const auto name = [] (Where w) { return std::string (w == Where::helper ? "in a helper" : w == Where::inside ? "inside Label" : "none"); };

    // The peak of the sum, and each track's plugin's latency in samples as rendered (0 without one).
    struct Result { float peak = 1.0f; double latencyA = 0, latencyB = 0; };

    // Back to "every plugin in a helper" however the render ends (a failed REQUIRE included), so
    // later tests don't load plugins inside.
    struct HelpersAgain { ~HelpersAgain() { setRunsInside (nullptr); } };

    const auto render = [&] (Where a, Where b)
    {
        HelpersAgain helpersAgain;
        Result result;
        TempFolder temp;
        auto song = Project::createUntitled (engine());
        auto& edit = song->getEdit();
        const auto tone = writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.5f);
        juce::StringArray errors;
        REQUIRE (song->importAudio ({ tone, tone }, nullptr, {}, errors).size() == 2);
        const auto tracks = te::getAudioTracks (edit);
        REQUIRE (tracks.size() == 2);
        channel::setInverted (*tracks[1], true, nullptr);

        const auto add = [&] (te::AudioTrack& track, Where where) -> juce::AudioPluginInstance*
        {
            if (where == Where::nowhere)
                return nullptr;

            setRunsInside ([where] (const juce::PluginDescription&) { return where == Where::inside; });
            juce::String error;
            auto plugin = scannedLibrary().create (edit, delayId, error);
            REQUIRE_MESSAGE (plugin != nullptr, error);
            instruments::appendUserPlugin (track, plugin);
            auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get());
            REQUIRE (external != nullptr);
            REQUIRE (external->getAudioPluginInstance() != nullptr);
            CHECK ((dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()) != nullptr) == (where == Where::helper));
            return external->getAudioPluginInstance();
        };

        // Each plugin is made under its own switch. The render must play those same two (the
        // switch says "helper" meanwhile; the check below shows neither was made again).
        auto* pluginA = add (*tracks[0], a);
        auto* pluginB = add (*tracks[1], b);
        setRunsInside ([] (const juce::PluginDescription&) { return false; });

        std::vector<juce::AudioPluginInstance*> made;
        for (auto* p : te::getAllPlugins (edit, false))
            if (auto* external = dynamic_cast<te::ExternalPlugin*> (p))
                made.push_back (external->getAudioPluginInstance());

        result.peak = renderPeak (edit, temp.dir.getChildFile ("Sum.wav"));

        // Rendering used the plugins made above (none was made again under another switch).
        std::vector<juce::AudioPluginInstance*> after;
        for (auto* p : te::getAllPlugins (edit, false))
            if (auto* external = dynamic_cast<te::ExternalPlugin*> (p))
                after.push_back (external->getAudioPluginInstance());
        CHECK (after == made);
        result.latencyA = pluginA != nullptr ? pluginA->getLatencySamples() : 0;
        result.latencyB = pluginB != nullptr ? pluginB->getLatencySamples() : 0;
        return result;
    };

    // Without a plugin the two cancel: the test can hear a null.
    CHECK (render (Where::nowhere, Where::nowhere).peak < 0.001f);

    for (const auto& [a, b] : { std::pair { Where::helper, Where::nowhere },
                                std::pair { Where::inside, Where::nowhere },
                                std::pair { Where::helper, Where::inside },
                                std::pair { Where::inside, Where::helper } })
    {
        const auto r = render (a, b);
        INFO ("first track's delay " << name (a) << " (" << r.latencyA << " samples), the inverted one's "
              << name (b) << " (" << r.latencyB << " samples)");
        for (const auto& [where, latency] : { std::pair { a, r.latencyA }, std::pair { b, r.latencyB } })
        {
            if (where == Where::inside) CHECK (latency == 300);
            if (where == Where::helper) CHECK (latency > 300); // plus the helper's block
        }
        CHECK (r.peak < 0.001f);
    }
}

TEST_CASE ("a plugin in a helper gets the parameter values of each block with that block")
{
    // Tracktion plays an automated plugin in short pieces, setting its parameters before each.
    // The helper runs a block behind: it must use the values set before each piece, not whatever
    // Label set last (the next piece's), or automation lands early (mixing step 7).
    const auto description = scannedLibrary().find (idOf ("Label Test Gain"));
    REQUIRE (description.has_value());
    juce::String error;
    auto plugin = isolation::IsolatedPlugin::create (*description, 48000.0, 256, error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    plugin->prepareToPlay (48000.0, 256); // played 256 samples (two pieces) behind

    juce::AudioProcessorParameter* gain = nullptr;
    for (auto* p : plugin->getParameters())
        if (p->getName (32) == "Gain")
            gain = p;
    REQUIRE (gain != nullptr);

    juce::AudioBuffer<float> buffer (2, 128);
    juce::MidiBuffer midi;

    // One 128-sample piece of a steady 0.1 with the gain at `value`; returns the level of what
    // comes out now (the piece two before).
    const auto piece = [&] (float value)
    {
        gain->setValue (value);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), 0.1f, buffer.getNumSamples());
        plugin->processBlock (buffer, midi);
        return buffer.getMagnitude (0, 0, buffer.getNumSamples());
    };

    const auto settle = [&]
    {
        float level = 0;
        for (int i = 0; i < 60; ++i)
        {
            level = piece (0.0f); // -24 dB
            juce::Thread::sleep (2);
        }
        return level;
    };

    const auto steady = settle();
    REQUIRE (steady > 0.001f);

    for (int trial = 0; trial < 5; ++trial)
    {
        // A burst the helper takes a while to work through (as when a busy computer lets it fall
        // behind), so B's value is set long before the helper gets to A.
        for (int i = 0; i < 200; ++i)
            piece (0.0f);

        piece (0.0f); // A, still at -24 dB...
        piece (1.0f); // ...B at +12 dB, set straight after, as Tracktion does
        juce::Thread::sleep (1000); // ample for the helper to catch up, even on a slow machine
        const auto a = piece (1.0f); // out now: A
        INFO ("trial " << trial << ": A came out at " << a << ", steady " << steady);
        CHECK (a == doctest::Approx (steady).epsilon (0.01));
        settle();
    }

    // The plugin moved the gain itself (here: settings given to it, as a song opening or a preset
    // does), then Label sets the value it had set before: that reaches the plugin too.
    for (int i = 0; i < 20; ++i)
    {
        piece (1.0f);
        juce::Thread::sleep (2);
    }
    juce::MemoryBlock loud;
    plugin->getStateInformation (loud);    // gain at +12 dB
    REQUIRE (settle() == doctest::Approx (steady).epsilon (0.01));
    plugin->setStateInformation (loud.getData(), (int) loud.getSize());
    CHECK (settle() == doctest::Approx (steady).epsilon (0.01)); // -24 dB again, as Label set it

    plugin->releaseResources();
}

TEST_CASE ("plugin automation: a VST3 parameter in a helper has a lane that plays, and playing doesn't change the saved song")
{
    // Mixing step 7: a third-party plugin's parameter gets a lane like a built-in effect's.
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];

    juce::String error;
    auto plugin = scannedLibrary().create (song->getEdit(), idOf ("Label Test Gain"), error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    instruments::appendUserPlugin (*track, plugin);
    REQUIRE (automation::isolatedOf (*plugin) != nullptr); // in a helper
    CHECK (automation::hasLanes (*plugin));

    te::AutomatableParameter* gain = nullptr;
    for (auto* p : plugin->getAutomatableParameters())
        if (p->getParameterName() == "Gain")
            gain = p;
    REQUIRE (gain != nullptr);
    CHECK (automation::parametersOf (*track).contains (gain));
    CHECK (automation::savedIdOf (*gain).startsWith ("native:"));

    // -6 dB for the first second, -24 dB for the second (0..1 over the plugin's -24..+12 dB).
    song->getEdit().getUndoManager().beginNewTransaction ("Automate");
    REQUIRE (automation::setPoints (*gain, juce::var (juce::Array<juce::var> { 0.0, 0.5, 0.0, 0.999, 0.5, 0.0, 1.0, 0.0, 0.0 }), &song->getEdit().getUndoManager()));
    REQUIRE (automation::isAutomated (*gain));
    CHECK (automation::savesSettledState (*plugin));

    const auto before = juce::JSON::toString (song->toJson());

    const auto out = temp.dir.getChildFile ("automated.wav");
    REQUIRE (te::Renderer::renderToFile (song->getEdit(), out, false));
    double rate = 0;
    const auto audio = readAudio (out, &rate);
    const auto level = [&] (double from, double to) { return juce::Decibels::gainToDecibels (audio.getMagnitude (0, (int) (from * rate), (int) ((to - from) * rate))); };
    CHECK (level (0.2, 0.8) == doctest::Approx (-12.0).epsilon (0.05));   // 0.5 (-6 dB) through -6 dB
    CHECK (level (1.2, 1.8) == doctest::Approx (-30.0).epsilon (0.05));   // through -24 dB

    // Playing moved the plugin's parameter along the curve; the song saves the same as before,
    // also once the plugin's helper has had time to report what it saw (its timer keeps the
    // plugin's settings every couple of seconds).
    juce::MessageManager::getInstance()->runDispatchLoopUntil (2500);
    CHECK (juce::JSON::toString (song->toJson()) == before);
    CHECK (automation::isolatedOf (*plugin)->lastTouchedParameter() == -1); // nothing moved in its window

    // The lane is saved under the plugin's own id and comes back on that parameter.
    const auto json = song->toJson();
    const auto& lanes = *json["tracks"][0]["automation"]["lanes"].getArray();
    bool found = false;
    for (const auto& lane : lanes)
        found = found || (lane["target"].toString() == "plugin" && lane["param"].toString().startsWith ("native:"));
    CHECK (found);

    REQUIRE (song->saveAs (temp.dir.getChildFile ("Automated Plugin")).wasOk());
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings);
    REQUIRE (reopened != nullptr);
    auto* again = instruments::userPlugins (*te::getAudioTracks (reopened->getEdit())[0])[0];
    REQUIRE (again != nullptr);
    te::AutomatableParameter* gainAgain = nullptr;
    for (auto* p : again->getAutomatableParameters())
        if (p->getParameterName() == "Gain")
            gainAgain = p;
    REQUIRE (gainAgain != nullptr);
    CHECK (gainAgain->getCurve().getNumPoints() == 3);

    // Opening gave the plugin its settings; the helper's report of every value isn't the user
    // moving them, so no control counts as last moved.
    juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
    REQUIRE (automation::isolatedOf (*again) != nullptr);
    CHECK (automation::isolatedOf (*again)->lastTouchedParameter() == -1);
}

TEST_CASE ("an edit in a plugin's own window is told once it is kept, so the song is saved again")
{
    auto song = Project::createUntitled (engine());
    auto track = song->getEdit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (song->getEdit()), nullptr);
    juce::String error;
    auto plugin = scannedLibrary().create (song->getEdit(), idOf ("Label Test Gain"), error);
    REQUIRE_MESSAGE (plugin != nullptr, error);
    instruments::appendUserPlugin (*track, plugin);
    auto* isolated = automation::isolatedOf (*plugin);
    REQUIRE (isolated != nullptr);

    int told = 0;
    isolation::setEditListener ([&] (isolation::IsolatedPlugin& p) { told += &p == isolated ? 1 : 100; });
    const juce::ScopeGuard forget { [] { isolation::setEditListener (nullptr); } };
    const auto wait = [&] (int until)
    {
        for (int i = 0; i < 80 && told < until; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
    };

    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    CHECK (told == 0); // loading isn't an edit

    const auto before = isolated->settledState();
    isolated->editForTesting (0, 0.2f);
    wait (1);
    CHECK (told == 1);
    CHECK (isolated->settledState() != before);

    isolated->editForTesting (-1, 0.0f); // settings that aren't parameters
    wait (2);
    CHECK (told == 2);

    // A key pressed in its window that the plugin has no use for comes to Label.
    juce::Array<juce::KeyPress> keys;
    isolation::setKeyListener ([&] (const juce::KeyPress& key) { keys.add (key); });
    isolated->keyForTesting (juce::KeyPress (juce::KeyPress::spaceKey));
    isolated->keyForTesting (juce::KeyPress ('S', juce::ModifierKeys::commandModifier, 0));
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    isolation::setKeyListener (nullptr);
    REQUIRE (keys.size() == 2);
    CHECK (keys[0] == juce::KeyPress (juce::KeyPress::spaceKey));
    CHECK (keys[1].getKeyCode() == 'S');
    CHECK (keys[1].getModifiers().isCommandDown());

    // Values Label sets (automation, the mixer) aren't edits in the window.
    isolated->getParameters()[0]->setValue (0.7f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (2500);
    CHECK (told == 2);
}

TEST_CASE ("a plugin's gestures reach Tracktion paired: a stray end is dropped, and a crash closes an open one")
{
    // Apple's Audio Unit views send gesture ends without begins (#66). The helper passes an end on
    // only while a begin is open...
    isolation::GestureGate gate;
    CHECK_FALSE (gate.end());          // stray: dropped
    gate.begin();
    CHECK (gate.end());                // closes the drag
    CHECK_FALSE (gate.end());          // a second end for it: dropped
    gate.begin();
    gate.begin();                      // nested
    CHECK (gate.end());
    CHECK (gate.end());
    CHECK_FALSE (gate.end());

    // ...and Label replays the counts so Tracktion sees one open gesture at a time, always closed.
    struct Tracktion
    {
        int open = 0, begins = 0, ends = 0, endsWithNoneOpen = 0;
        void apply (isolation::GestureReplay::Steps s)
        {
            if (s.endFirst) end();
            if (s.begin)    { ++open; ++begins; }
            if (s.endAfter) end();
        }
        void end() { ++ends; if (open == 0) ++endsWithNoneOpen; else --open; }
    };

    isolation::GestureReplay replay;
    Tracktion t;
    t.apply (replay.step (0, 0));      // nothing yet
    CHECK (t.begins == 0);
    t.apply (replay.step (1, 0));      // a drag began
    CHECK (t.open == 1);
    t.apply (replay.step (1, 0));      // still dragging
    CHECK ((t.open == 1 && t.begins == 1));
    t.apply (replay.step (1, 1));      // ended
    CHECK (t.open == 0);
    t.apply (replay.step (2, 2));      // a whole drag between two looks: begun and ended
    CHECK ((t.begins == 2 && t.ends == 2 && t.open == 0));
    t.apply (replay.step (3, 2));      // another began...
    t.apply (replay.step (4, 3));      // ...ended, and the next began, between two looks
    CHECK ((t.open == 1 && t.begins == 4 && t.ends == 3));
    t.apply (replay.step (4, 4));
    CHECK (t.open == 0);
    CHECK (t.endsWithNoneOpen == 0);

    // The helper crashes mid-drag: Label closes it (nothing else will), and a fresh helper's
    // counts start from 0 again.
    t.apply (replay.step (5, 4));
    CHECK (t.open == 1);
    if (replay.reset())
        t.end();
    CHECK (t.open == 0);
    CHECK_FALSE (replay.reset());      // once
    t.apply (replay.step (1, 0));
    t.apply (replay.step (1, 1));
    CHECK ((t.open == 0 && t.endsWithNoneOpen == 0 && t.begins == t.ends));
}
