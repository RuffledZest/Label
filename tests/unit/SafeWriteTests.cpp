// Writing whole files (daw/SafeWrite): a disk that fills up mid-write leaves the old file, and says so.
#include <limits>
#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/SafeWrite.h"

#if ! JUCE_WINDOWS
 #include <csignal>
 #include <sys/resource.h>
#endif

using namespace label;
using namespace label::test;

namespace
{
   #if ! JUCE_WINDOWS
    /** While it lives, no file this process writes gets longer than `bytes`: writes fail as on a full disk. */
    struct FullDisk
    {
        explicit FullDisk (rlim_t bytes)
        {
            std::signal (SIGXFSZ, SIG_IGN);
            getrlimit (RLIMIT_FSIZE, &before);
            auto small = before;
            small.rlim_cur = bytes;
            setrlimit (RLIMIT_FSIZE, &small);
        }

        ~FullDisk()    { setrlimit (RLIMIT_FSIZE, &before); }

        rlimit before {};
    };
   #endif
}

TEST_CASE ("safe write: text and data replace what was there")
{
    TempFolder temp;
    const auto file = temp.dir.getChildFile ("a.txt");
    REQUIRE (safewrite::text (file, "first"));
    REQUIRE (safewrite::text (file, juce::String::fromUTF8 ("se\xc3\xa9\nline")));

    // The same bytes as JUCE's own.
    const auto juces = temp.dir.getChildFile ("b.txt");
    REQUIRE (juces.replaceWithText (juce::String::fromUTF8 ("se\xc3\xa9\nline")));
    CHECK (file.hasIdenticalContentTo (juces));

    CHECK (safewrite::data (file, "xyz", 3));
    CHECK (file.loadFileAsString() == "xyz");
    CHECK (safewrite::text (file, {}));
    CHECK (file.getSize() == 0);
    CHECK (temp.dir.getNumberOfChildFiles (juce::File::findFiles) == 2); // no temporary file left

    CHECK_FALSE (safewrite::text (temp.dir.getChildFile ("no such folder").getChildFile ("c.txt"), "x"));
}

#if ! JUCE_WINDOWS
TEST_CASE ("safe write: a full disk leaves the old file and says so")
{
    TempFolder temp;
    const auto file = temp.dir.getChildFile ("song.json");
    REQUIRE (safewrite::text (file, "the good one"));
    const auto big = juce::String::repeatedString ("0123456789", 20000);

    {
        const FullDisk full (50000);
        CHECK_FALSE (safewrite::text (file, big));
    }

    CHECK (file.loadFileAsString() == "the good one");
    CHECK (temp.dir.getNumberOfChildFiles (juce::File::findFiles) == 1);
    CHECK (safewrite::text (file, big));
}

TEST_CASE ("safe write: a song saved to a full disk says so and keeps the last save")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    REQUIRE (song != nullptr);
    REQUIRE (song->saveAs (temp.dir.getChildFile ("Full.label")).wasOk());
    const auto json = song->getBundle().getChildFile ("project.json");
    const auto before = json.loadFileAsString();

    for (int i = 0; i < 40; ++i)
        song->getEdit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (song->getEdit()), nullptr);

    {
        const FullDisk full ((rlim_t) before.getNumBytesAsUTF8() + 500);
        CHECK (song->save().failed());
    }

    CHECK (json.loadFileAsString() == before);
    CHECK (song->hasUnsavedChanges());
    CHECK (song->save().wasOk());
    CHECK (json.loadFileAsString() != before);
}
#endif

TEST_CASE ("a write that fails with room on the disk isn't blamed on a full disk")
{
    TempFolder temp;
    const auto file = temp.dir.getChildFile ("a file");
    REQUIRE (file.replaceWithText ("x"));

    const auto inside = file.getChildFile ("song").getChildFile ("project.json"); // a file is no folder
    CHECK_FALSE (safewrite::text (inside, "x"));
    CHECK (safewrite::likelyReason (inside).contains ("allowed to write there"));

    // More than any disk has: that is the reason, though there is room for a small file.
    CHECK (safewrite::likelyReason (inside, std::numeric_limits<juce::int64>::max()) == "The disk is full.");
    CHECK (safewrite::bytesFree (inside).has_value());
}

TEST_CASE ("a render that won't fit on the disk is refused, saying how much room it needs")
{
    TempFolder temp;
    const auto target = temp.dir.getChildFile ("not made yet").getChildFile ("Track Freeze.wav");
    REQUIRE (safewrite::bytesFree (target).has_value());

    CHECK (safewrite::roomProblem (target, 0.0, 48000.0).isEmpty());

    // As long as fills the disk and more.
    const auto tooLong = (double) *safewrite::bytesFree (target) / (48000.0 * 8.0) * 1.5;
    const auto problem = safewrite::roomProblem (target, tooLong, 48000.0);
    CHECK (problem.contains ("enough room on the disk"));
    CHECK (problem.contains (" MB are free"));
    CHECK_FALSE (target.getParentDirectory().exists()); // asking makes no folders
}
