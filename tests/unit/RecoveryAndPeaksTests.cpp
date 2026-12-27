#include "TestHelpers.h"
#include "daw/AppFolders.h"
#include "daw/PeakCache.h"
#include "daw/Project.h"
#include "daw/Recovery.h"

#if JUCE_WINDOWS
 #include <share.h>
#else
 #include <sys/stat.h>
#endif

using namespace label;
using namespace label::test;

TEST_CASE ("recovery snapshot: write, find, clear")
{
    recovery::clear();
    CHECK_FALSE (recovery::find().has_value());

    recovery::Snapshot s;
    s.bundle = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Some Song.label");
    s.untitled = false;
    s.savedAt = juce::Time (2026, 9, 17, 1, 59);
    auto* project = new juce::DynamicObject();
    project->setProperty ("format", "label-project");
    s.project = juce::var (project);

    REQUIRE (recovery::write (s).wasOk());
    CHECK (recovery::folder().getChildFile ("recovery.json").existsAsFile());

    const auto found = recovery::find();
    REQUIRE (found.has_value());
    CHECK (found->bundle == s.bundle);
    CHECK_FALSE (found->untitled);
    CHECK (found->savedAt == s.savedAt);
    CHECK (found->project["format"].toString() == "label-project");

    recovery::clear();
    CHECK_FALSE (recovery::find().has_value());
}

TEST_CASE ("the data folder (untitled songs, recovery, crash notes) is the platform's per-user app data folder")
{
    const auto folder = label::localDataFolder();
    CHECK (folder.getFileName() == label::appFolderName());
    CHECK (label::appFolderName().startsWith (LABEL_PRODUCT_NAME));

   #if JUCE_MAC
    // Not ~/Library itself, which is what JUCE's userApplicationDataDirectory is on macOS.
    CHECK (folder.getParentDirectory() == juce::File ("~/Library/Application Support"));

    // Tracktion's Settings.xml and temporary files go there too, not into ~/Library/<name>.
    CHECK (engine().getPropertyStorage().getAppPrefsFolder() == folder);
    CHECK (engine().getTemporaryFileManager().getTempDirectory().isAChildOf (folder));
   #elif JUCE_WINDOWS
    CHECK (folder.getParentDirectory() == juce::File::getSpecialLocation (juce::File::windowsLocalAppData));
   #endif
}

TEST_CASE ("a damaged recovery file is ignored, not trusted")
{
    recovery::folder().createDirectory();
    recovery::folder().getChildFile ("recovery.json").replaceWithText ("{ \"bundle\": ");
    CHECK_FALSE (recovery::find().has_value());
    recovery::clear();
}

TEST_CASE ("a Save As that fails partway leaves nothing behind, so the same name works next time")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    REQUIRE (song != nullptr);
    const auto from = song->getBundle();
    song->getAudioFolder().createDirectory();
    const auto take = song->getAudioFolder().getChildFile ("take.wav");
    REQUIRE (take.replaceWithText ("not really a recording"));
    const auto target = temp.dir.getChildFile ("My Song.label");

    // A file that can't be read, as when another program holds it.
   #if JUCE_WINDOWS
    auto* held = _wfsopen (take.getFullPathName().toWideCharPointer(), L"rb", _SH_DENYRW);
    REQUIRE (held != nullptr);
   #else
    REQUIRE (chmod (take.getFullPathName().toRawUTF8(), 0) == 0);
   #endif

    const auto failed = song->saveAs (target);

   #if JUCE_WINDOWS
    fclose (held);
   #else
    chmod (take.getFullPathName().toRawUTF8(), 0644);
   #endif

    REQUIRE (failed.failed());
    CHECK_FALSE (target.exists());
    CHECK (song->getBundle() == from);
    CHECK (song->isUntitled());

    REQUIRE (song->saveAs (target).wasOk());
    CHECK (target.getChildFile ("audio").getChildFile ("take.wav").loadFileAsString() == "not really a recording");
}

TEST_CASE ("waveform peaks")
{
    TempFolder temp;
    const auto audio = writeSine (temp.dir.getChildFile ("sine.wav"), 1.0, 440.0, 0.5f);
    const auto cache = temp.dir.getChildFile ("cache");

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    PeakCache peaks (formats);

    juce::String readyKey;
    peaks.onReady = [&] (const juce::String& key) { readyKey = key; };

    bool ready = true;
    const auto key = peaks.request (audio, cache, ready);
    CHECK_FALSE (ready); // computed in the background
    REQUIRE (waitFor ([&] { return readyKey == key; }));

    peaks.request (audio, cache, ready);
    CHECK (ready);

    juce::MemoryBlock block;
    REQUIRE (peaks.fileFor (key, cache).loadFileAsData (block));
    const auto* data = static_cast<const float*> (block.getData());
    const auto numFloats = block.getSize() / sizeof (float);

    SUBCASE ("header: version, rate, bin size, bin count")
    {
        CHECK (data[0] == 1.0f);
        CHECK (data[1] == 48000.0f);
        CHECK (data[2] == (float) PeakCache::samplesPerBin);
        CHECK (data[3] == (float) ((48000 + PeakCache::samplesPerBin - 1) / PeakCache::samplesPerBin));
        CHECK (numFloats == 4 + 2 * (size_t) data[3]);
    }

    SUBCASE ("values follow the signal (a 0.5 sine)")
    {
        float lo = 0, hi = 0;
        for (size_t i = 4; i < numFloats; i += 2)
        {
            lo = std::min (lo, data[i]);
            hi = std::max (hi, data[i + 1]);
        }
        CHECK (hi == doctest::Approx (0.5).epsilon (0.01));
        CHECK (lo == doctest::Approx (-0.5).epsilon (0.01));
    }

    SUBCASE ("a file cut short is made again")
    {
        const auto file = peaks.fileFor (key, cache);
        REQUIRE (file.replaceWithData (block.getData(), block.getSize() / 2));

        PeakCache nextStart (formats); // as after a restart
        juce::String again;
        nextStart.onReady = [&] (const juce::String& k) { again = k; };
        CHECK (nextStart.request (audio, cache, ready) == key);
        CHECK_FALSE (ready);
        REQUIRE (waitFor ([&] { return again == key; }));
        nextStart.request (audio, cache, ready);
        CHECK (ready);
        CHECK (file.getSize() == (juce::int64) block.getSize());
    }

    SUBCASE ("peaks that can't be written aren't announced, and are tried again later")
    {
        const auto blocked = temp.dir.getChildFile ("blocked"); // a file where the cache folder should be
        REQUIRE (blocked.replaceWithText ("x"));

        PeakCache full (formats);
        int announced = 0;
        full.onReady = [&] (const juce::String&) { ++announced; };
        full.request (audio, blocked, ready);
        CHECK_FALSE (waitFor ([&] { return announced > 0; }, 1500));

        // There is room again: not before the wait is over, then it works.
        REQUIRE (blocked.deleteFile());
        full.request (audio, blocked, ready);
        CHECK_FALSE (waitFor ([&] { return announced > 0; }, 1500));
        full.retryAfterMs = 0;
        full.request (audio, blocked, ready);
        REQUIRE (waitFor ([&] { return announced == 1; }));
        full.request (audio, blocked, ready);
        CHECK (ready);
    }

    SUBCASE ("keys can't escape the cache folder")
    {
        CHECK (peaks.fileFor ("../../evil", cache) == juce::File());
    }

    SUBCASE ("changing the file changes its key")
    {
        juce::Thread::sleep (1100); // file times have 1 s resolution on some systems
        writeSine (audio, 0.5);
        bool r = false;
        CHECK (peaks.request (audio, cache, r) != key);
    }
}
