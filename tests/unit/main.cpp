// Label unit tests (doctest). Run: LabelTests[.exe], or ctest from the build folder.
#define DOCTEST_CONFIG_IMPLEMENT
#if defined (_WIN32)
 #include <crtdbg.h>
#endif
#include "TestHelpers.h"
#include "isolation/IsolatedPlugin.h"
#include "TestVoice.h"
#include "vocal/core/VocalRenderer.h" // after doctest: macOS headers have a struct called label
#include "app/FullSpeed.h"
#include "daw/AppFolders.h"
#include "daw/PropertyStorage.h"
#include "daw/Effects.h"
#include "daw/SystemAudio.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Recording.h"
#include "voicehost/Protocol.h"

#include <atomic>
#include <cstdlib>

namespace label::test
{

namespace
{
    struct HeadlessBehaviour final : te::EngineBehaviour
    {
        bool autoInitialiseDeviceManager() override    { return false; }
        bool shouldOpenAudioInputByDefault() override   { return false; }
        juce::File getFileForNewAudioRecording (te::Track& track, const juce::String& extension) override { return recording::fileForTake (track, extension); }
        // As in the app (DawEngine.cpp): muted tracks feed no buses, but for stem renders.
        bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin& send) override { return Exporter::sendsWhileMuted (send); }
        void newClipCreated (te::Clip& clip, bool) override { instruments::newClipCreated (clip); }
    };

    std::unique_ptr<te::Engine> sharedEngine;
    std::function<bool (const juce::PluginDescription&)> runsInside;
}

void setRunsInside (std::function<bool (const juce::PluginDescription&)> f)
{
    runsInside = std::move (f);
}

te::Engine& engine()
{
    if (sharedEngine == nullptr)
    {
        sharedEngine = std::make_unique<te::Engine> (std::make_unique<PropertyStorage>(), nullptr, std::make_unique<HeadlessBehaviour>()); // as the app
        effects::registerBuiltIns (*sharedEngine);
        systemaudio::addTo (sharedEngine->getAudioFileFormatManager().readFormatManager);
        // As the app: third-party plugins in helpers, unless a test sets the switch.
        isolation::install (*sharedEngine, [] (const juce::PluginDescription& d) { return runsInside != nullptr && runsInside (d); });
    }

    return *sharedEngine;
}

void destroyEngine()
{
    sharedEngine.reset();
}

// Each folder gets a name no earlier folder of this run had: Tracktion caches an audio file's
// contents by its full path, so a test writing input.wav where a finished test's folder was
// would play that test's audio.
TempFolder::TempFolder()
    : dir ([] {
          static std::atomic<int> made { 0 };
          return juce::File::getSpecialLocation (juce::File::tempDirectory)
              .getNonexistentChildFile (appFolderName() + "-" + juce::String (++made) + "-", {}, false);
      }())
{
    dir.createDirectory();
}

TempFolder::~TempFolder()
{
    dir.deleteRecursively();
}

juce::File writeSine (const juce::File& file, double seconds, double hz, float amplitude)
{
    constexpr double rate = 48000.0;
    const auto numSamples = (int) std::lround (seconds * rate);

    juce::AudioBuffer<float> buffer (2, numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        const auto v = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate);
        buffer.setSample (0, i, v);
        buffer.setSample (1, i, v);
    }

    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    REQUIRE (writer != nullptr);
    writer->writeFromAudioSampleBuffer (buffer, 0, numSamples);
    return file;
}

juce::AudioBuffer<float> readAudio (const juce::File& file, double* sampleRate)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    REQUIRE (reader != nullptr);

    juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&buffer, 0, (int) reader->lengthInSamples, 0, true, true);

    if (sampleRate != nullptr)
        *sampleRate = reader->sampleRate;

    return buffer;
}

bool waitFor (std::function<bool()> condition, int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    while (! condition())
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;

        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    }

    return true;
}

BusyBackgroundThreads::BusyBackgroundThreads()
{
    struct Hold final : juce::ThreadPoolJob
    {
        explicit Hold (BusyBackgroundThreads& o) : juce::ThreadPoolJob ("busy"), owner (o) {}

        JobStatus runJob() override
        {
            ++owner.started;
            owner.released.wait (30000);
            ++owner.ended; // the last use of owner
            return jobHasFinished;
        }

        BusyBackgroundThreads& owner;
    };

    auto& pool = engine().getBackgroundJobs().getPool();
    for (queued = 0; queued < pool.getNumThreads(); ++queued)
        pool.addJob (new Hold (*this), true);
}

BusyBackgroundThreads::~BusyBackgroundThreads()
{
    release();

    // Every hold refers to this object, including any still queued behind another job: wait
    // for all of them to end (once released, each ends as soon as it runs).
    while (ended.load() < queued)
        juce::Thread::sleep (1);
}

bool BusyBackgroundThreads::allBusy (int timeoutMs)
{
    return waitFor ([this] { return started.load() == queued; }, timeoutMs);
}

void BusyBackgroundThreads::release()
{
    released.signal();
}

} // namespace label::test

int main (int argc, char** argv)
{
    // Else Windows slows the tests down while nobody uses the PC, enough for some to fail.
    label::fullspeed::ask();

   #if JUCE_WINDOWS && JUCE_DEBUG
    // A debug-runtime error (heap corruption, a failed CRT check) prints and fails the run instead
    // of opening a dialog that waits for a click, which would hang CI and scripted runs.
    for (auto type : { _CRT_ERROR, _CRT_ASSERT })
    {
        _CrtSetReportMode (type, _CRTDBG_MODE_FILE);
        _CrtSetReportFile (type, _CRTDBG_FILE_STDERR);
    }
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
   #endif

    juce::ScopedJuceInitialiser_GUI juce;

    // Run as a voice helper that starts but never answers (VoiceHostTests, "closing while a helper starts").
    if (argc > 1 && juce::String (argv[1]).startsWith (juce::String ("--") + label::voicehost::commandLineId))
    {
        struct Silent final : juce::ChildProcessWorker {} helper;
        helper.initialiseFromCommandLine (argv[1], label::voicehost::commandLineId, label::voicehost::silenceTimeoutMs);
        juce::Thread::sleep (12000);
        return 0;
    }

    // "LabelTests --make-test-voice <folder>": writes the synthetic test voicebank for the
    // end-to-end tests (so both test suites sing with the same voice) and exits.
    if (argc == 3 && juce::String (argv[1]) == "--make-test-voice")
    {
        const auto folder = label::test::makeTestVoicebank (juce::File (juce::String::fromUTF8 (argv[2])));
        std::puts (folder.getFullPathName().toRawUTF8());
        return 0;
    }

    // "LabelTests --make-test-voice-en <folder>": the same for the English (ARPAsing) test voice.
    if (argc == 3 && juce::String (argv[1]) == "--make-test-voice-en")
    {
        const auto folder = label::test::makeTestEnglishVoicebank (juce::File (juce::String::fromUTF8 (argv[2])));
        std::puts (folder.getFullPathName().toRawUTF8());
        return 0;
    }

    // A crash in a test should say where, not just "SIGSEGV".
    juce::SystemStats::setApplicationCrashHandler ([] (void*)
    {
        std::fputs (("\nCrash. Stack:\n" + juce::SystemStats::getStackBacktrace() + "\n").toRawUTF8(), stderr);
        std::fflush (stderr);
    });

    // Start from a clean slate: this build's data folder is LabelTests (and the part's name, when
    // parts run side by side), never the real app's.
    label::localDataFolder().deleteRecursively();

    // The helpers the tests crash on purpose write their crash notes there too, not into the
    // user's own Crashes folder (#66: dozens piled up there). Helpers inherit this.
    const auto crashNotes = label::localDataFolder().getChildFile ("Crashes").getFullPathName();
   #if JUCE_WINDOWS
    _putenv_s ("LABEL_CRASH_FOLDER", crashNotes.toRawUTF8());
   #else
    setenv ("LABEL_CRASH_FOLDER", crashNotes.toRawUTF8(), 1);
   #endif

    label::vocal::VocalEngine::renderPriority = juce::Thread::Priority::normal; // see there

    doctest::Context context (argc, argv);
    const auto result = context.run();

    label::test::destroyEngine();
    label::localDataFolder().deleteRecursively();
    return result;
}
