// The File menu's recent songs (engine/daw/RecentSongs.h).
#include "TestHelpers.h"
#include "daw/RecentSongs.h"

using namespace label;
using namespace label::test;

TEST_CASE ("recent songs: newest first, no doubles, ten at most, kept in the settings")
{
    TempFolder temp;
    const auto file = temp.dir.getChildFile ("Test.settings");
    const auto song = [&] (const juce::String& name) { return temp.dir.getChildFile (name + ".label"); };
    juce::PropertiesFile::Options options;

    {
        juce::PropertiesFile settings (file, options);
        CHECK (recentsongs::list (settings).isEmpty());
        recentsongs::add (settings, song ("A"));
        recentsongs::add (settings, song (juce::String::fromUTF8 ("歌")));
        recentsongs::add (settings, song ("A"));
        REQUIRE (settings.save());
    }

    juce::PropertiesFile settings (file, options);
    auto paths = recentsongs::list (settings);
    REQUIRE (paths.size() == 2);
    CHECK (paths[0] == song ("A").getFullPathName());
    CHECK (paths[1] == song (juce::String::fromUTF8 ("歌")).getFullPathName());

    recentsongs::forget (settings, song ("A"));
    CHECK (recentsongs::list (settings).size() == 1);

    for (int i = 0; i < 12; ++i)
        recentsongs::add (settings, song ("Song " + juce::String (i)));
    paths = recentsongs::list (settings);
    CHECK (paths.size() == recentsongs::maxSongs);
    CHECK (paths[0] == song ("Song 11").getFullPathName());

    settings.setValue (recentsongs::settingName(), "not a list");
    CHECK (recentsongs::list (settings).isEmpty());
}
