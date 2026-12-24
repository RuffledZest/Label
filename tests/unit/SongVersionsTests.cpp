// A song's earlier versions (engine/daw/SongVersions): kept by saves, thinned out, and opened again.
#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/SongNotes.h"
#include "daw/SongVersions.h"

using namespace label;
using namespace label::test;

TEST_CASE ("earlier versions: a save keeps what it replaces, and one opens again as unsaved work")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    songnotes::setText (song->getEdit(), "first", nullptr);
    const auto bundle = temp.dir.getChildFile ("Song.label");
    REQUIRE (song->saveAs (bundle).wasOk());
    CHECK (songversions::list (bundle).empty()); // nothing was replaced

    REQUIRE (song->save().wasOk());
    CHECK (songversions::list (bundle).empty()); // saved again unchanged

    songnotes::setText (song->getEdit(), "second", nullptr);
    REQUIRE (song->save().wasOk());
    const auto versions = songversions::list (bundle);
    REQUIRE (versions.size() == 1);
    CHECK (std::abs ((versions[0].savedAt - juce::Time::getCurrentTime()).inMinutes()) < 5.0);

    juce::var json;
    REQUIRE (songversions::read (bundle, versions[0].id, json).wasOk());
    CHECK (json["notes"].toString() == "first");

    juce::String error;
    juce::StringArray warnings;
    auto earlier = Project::open (engine(), bundle, error, warnings, &json);
    REQUIRE (earlier != nullptr);
    CHECK (songnotes::textOf (earlier->getEdit()) == "first");
    CHECK (earlier->hasUnsavedChanges());
    CHECK (bundle.getChildFile ("project.json").loadFileAsString().contains ("second")); // left as it was

    // Saved, it is the song, and the one it replaced can be had back in turn, even when both were
    // written at the same time as far as the disk knows (Linux: in the same second).
    bundle.getChildFile ("project.json").setLastModificationTime (versions[0].savedAt);
    REQUIRE (earlier->save().wasOk());
    REQUIRE (songversions::list (bundle).size() == 2);
    REQUIRE (songversions::read (bundle, songversions::list (bundle)[0].id, json).wasOk());
    CHECK (json["notes"].toString() == "second");

    // Not a version: another file of the song's, or one that's gone.
    CHECK (songversions::read (bundle, "../project.json", json).failed());
    CHECK (songversions::read (bundle, "20200101T000000.000Z.json", json).failed());
}

TEST_CASE ("earlier versions: the newest stay, older ones thin out")
{
    const auto now = juce::Time::getCurrentTime();
    std::vector<juce::Time> times;
    for (int minute = 0; minute < 3 * 24 * 60; ++minute) // a save a minute for three days
        times.push_back (now - juce::RelativeTime::minutes (minute));

    const auto keep = songversions::worthKeeping (times);
    REQUIRE (keep.size() == times.size());
    for (size_t i = 0; i < 5; ++i)
        CHECK (keep[i]);
    CHECK_FALSE (keep[5]);
    CHECK (keep[14]); // ten minutes before the fifth
    CHECK (std::count (keep.begin(), keep.end(), true) == 60);

    // Saves days apart all stay.
    times.clear();
    for (int day = 0; day < 40; ++day)
        times.push_back (now - juce::RelativeTime::days (day * 2));
    const auto apart = songversions::worthKeeping (times);
    CHECK (std::count (apart.begin(), apart.end(), true) == 40);
    CHECK (songversions::worthKeeping ({}).empty());
}
