// A song's earlier versions (engine/daw/SongVersions): kept by saves, thinned out, and opened again.
#include "TestHelpers.h"
#include "daw/PitchEdits.h"
#include "daw/Project.h"
#include "daw/SongNotes.h"
#include "daw/SongVersions.h"
#include "daw/VersionSound.h"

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

TEST_CASE ("earlier versions: one is heard without opening it, from the same place and as loud as the others")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track->insertWaveClip ("Tone", writeSine (temp.dir.getChildFile ("tone.wav"), 40.0, 440.0, 0.2f),
                                    { { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (40.0) } }, false) != nullptr);
    const auto bundle = temp.dir.getChildFile ("Song.label");
    REQUIRE (song->saveAs (bundle).wasOk());
    track->getVolumePlugin()->setVolumeDb (-18.0f);
    REQUIRE (song->save().wasOk());
    const auto versions = songversions::list (bundle);
    REQUIRE (versions.size() == 1);
    juce::var loud;
    REQUIRE (songversions::read (bundle, versions[0].id, loud).wasOk());
    const auto quiet = song->toJson();

    VersionSound sound (engine());
    const auto hear = [&] (const juce::var& json, double from, const char* name)
    {
        std::optional<VersionSound::Sound> heard;
        sound.render (bundle, json, from, 48000.0, temp.dir.getChildFile (name), [&] (juce::Result r, VersionSound::Sound s)
        {
            CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
            heard = s;
        });
        REQUIRE (waitFor ([&] { return heard.has_value(); }, 60000));
        CHECK_FALSE (sound.isBusy());
        return *heard;
    };
    const auto levelOf = [] (const juce::File& f)
    {
        const auto audio = readAudio (f);
        CHECK (audio.getNumSamples() == doctest::Approx (20.0 * 48000.0).epsilon (0.01));
        return juce::Decibels::gainToDecibels (audio.getRMSLevel (0, 0, audio.getNumSamples()));
    };

    const auto before = hear (loud, 10.0, "before.wav"), now = hear (quiet, 10.0, "now.wav");
    CHECK (before.start == 10.0);
    CHECK (now.start == 10.0);
    CHECK (std::abs (levelOf (before.file) - levelOf (now.file)) < 0.3f); // 18 dB apart in the song
    CHECK (hear (loud, 300.0, "late.wav").start == doctest::Approx (20.0)); // past its end: its last part

    // The open song is as it was; one stopped says nothing more.
    CHECK_FALSE (song->hasUnsavedChanges());
    bool told = false;
    sound.render (bundle, loud, 0.0, 48000.0, temp.dir.getChildFile ("stopped.wav"), [&] (juce::Result, VersionSound::Sound) { told = true; });
    CHECK (sound.isBusy());
    sound.stop();
    CHECK_FALSE (sound.isBusy());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (500);
    CHECK_FALSE (told);
}

TEST_CASE ("earlier versions: one is heard with its pitch edits, and the song's folder stays as it is")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (song->saveAs (temp.dir.getChildFile ("Song.label")).wasOk());
    auto clip = track->insertWaveClip ("Sung", writeSine (song->getAudioFolder().getChildFile ("sung.wav"), 2.0, 220.0, 0.3f),
                                       { { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) } }, false);
    REQUIRE (clip != nullptr);
    pitchedits::setEdits (*clip, { { 0.0, 2.0, 12.0 } }, nullptr); // an octave up, its corrected copy not made
    const auto files = [&]
    {
        auto all = song->getBundle().findChildFiles (juce::File::findFiles, true);
        all.sort();
        return all;
    };
    const auto before = files();

    VersionSound sound (engine());
    std::optional<VersionSound::Sound> heard;
    const auto sounds = temp.dir.getChildFile ("sounds");
    sounds.createDirectory();
    sound.render (song->getBundle(), song->toJson(), 0.0, 48000.0, sounds.getChildFile ("now.wav"), [&] (juce::Result r, VersionSound::Sound s)
    {
        CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
        heard = s;
    });
    REQUIRE (waitFor ([&] { return heard.has_value(); }, 60000));
    CHECK (files() == before);

    // One second from its middle: 440 cycles, not the 220 that were recorded.
    const auto audio = readAudio (heard->file);
    REQUIRE (audio.getNumSamples() > 72000);
    int cycles = 0;
    for (int i = 24000; i < 72000; ++i)
        cycles += audio.getSample (0, i - 1) < 0.0f && audio.getSample (0, i) >= 0.0f ? 1 : 0;
    CHECK (std::abs (cycles - 440) <= 4);
}
