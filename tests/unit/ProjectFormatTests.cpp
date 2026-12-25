#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::String text (const juce::var& json) { return juce::JSON::toString (json, true); }

    /** A small but varied song: two tracks with settings, a trimmed and moved clip, tempo and metre. */
    std::unique_ptr<Project> makeSong (const juce::File& sourceFolder)
    {
        auto project = Project::createUntitled (engine());
        juce::StringArray errors;
        const auto clips = project->importAudio ({ writeSine (sourceFolder.getChildFile ("a.wav"), 2.0),
                                                   writeSine (sourceFolder.getChildFile ("b.wav"), 3.0, 330.0) },
                                                 nullptr, {}, errors);
        REQUIRE (errors.isEmpty());
        REQUIRE (clips.size() == 2);

        auto& edit = project->getEdit();
        edit.tempoSequence.getTempo (0)->setBpm (97.5);
        edit.tempoSequence.getTimeSig (0)->numerator = 3;

        auto tracks = te::getAudioTracks (edit);
        tracks[0]->setMute (true);
        tracks[1]->setSolo (true);
        tracks[1]->setColour (juce::Colour (0xff5b8def));
        tracks[1]->getVolumePlugin()->setVolumeDb (-6.0f);
        tracks[1]->getVolumePlugin()->setPan (0.25f);

        clips[1]->setPosition ({ { tracktion::TimePosition::fromSeconds (1.5), tracktion::TimePosition::fromSeconds (3.0) },
                                 tracktion::TimeDuration::fromSeconds (0.5) });
        clips[1]->setGainDB (-3.0f);
        return project;
    }
}

TEST_CASE ("project.json round trip keeps every field")
{
    TempFolder temp;
    auto song = makeSong (temp.dir);
    const auto bundle = song->getBundle();
    const auto saved = song->toJson();

    juce::StringArray warnings;
    juce::String error;
    auto reopened = Project::open (engine(), bundle, error, warnings, &saved);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    CHECK (text (reopened->toJson()) == text (saved));
}

TEST_CASE ("project.json content")
{
    TempFolder temp;
    auto song = makeSong (temp.dir);
    const auto json = song->toJson();

    CHECK (json["format"].toString() == "label-project");
    CHECK ((int) json["version"] == format::currentVersion);
    CHECK ((double) json["tempo"]["changes"][0]["bpm"] == doctest::Approx (97.5));
    CHECK ((int) json["tempo"]["timeSignature"][0] == 3);

    const auto& tracks = *json["tracks"].getArray();
    REQUIRE (tracks.size() == 2);
    CHECK ((bool) tracks[0]["mute"]);
    CHECK ((bool) tracks[1]["solo"]);
    CHECK ((double) tracks[1]["volumeDb"] == doctest::Approx (-6.0));

    SUBCASE ("audio inside the bundle is stored relative to it")
    {
        CHECK (tracks[0]["clips"][0]["source"].toString() == "audio/a.wav");
    }

    SUBCASE ("trim and gain")
    {
        const auto& clip = tracks[1]["clips"][0];
        CHECK ((double) clip["start"] == doctest::Approx (1.5));
        CHECK ((double) clip["length"] == doctest::Approx (1.5));
        CHECK ((double) clip["offset"] == doctest::Approx (0.5));
        CHECK ((double) clip["gainDb"] == doctest::Approx (-3.0));
    }

    SUBCASE ("colours are stored as #RRGGBB and read back opaque (regression)")
    {
        CHECK (tracks[1]["colour"].toString() == "#5B8DEF");

        juce::StringArray warnings;
        juce::String error;
        auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
        REQUIRE (reopened != nullptr);
        CHECK (te::getAudioTracks (reopened->getEdit())[1]->getColour() == juce::Colour (0xff5b8def));
    }
}

TEST_CASE ("a song from before format 19 that pans keeps its loudness; others get the new pan law")
{
    const auto older = [] (const char* track)
    {
        return juce::JSON::parse (juce::String (R"({ "format": "label-project", "version": 18, "tempo": { "changes": [{ "beat": 0, "bpm": 120 }], "timeSignature": [4, 4] },
            "tracks": [{ "id": "1", "name": "A", "kind": "audio", "clips": [], "plugins": [], "sends": [])") + track + "}] }");
    };

    const auto lawOf = [] (const juce::var& json, juce::var& savedAgain)
    {
        TempFolder temp;
        auto song = Project::createUntitled (engine());
        CHECK (song->getEdit().editPanLaw == te::PanLaw3dBSides); // a new song
        juce::StringArray warnings;
        REQUIRE (format::read (json, song->getEdit(), temp.dir, warnings).wasOk());
        savedAgain = format::write (song->getEdit(), temp.dir);
        return te::getAudioTracks (song->getEdit())[0]->getVolumePlugin()->getPanLaw();
    };

    juce::var saved;

    for (const auto* pans : { R"(, "pan": -0.5)",
                              R"(, "automation": { "mode": "read", "lanes": [{ "target": "pan", "points": [] }] })",
                              R"(, "midiControls": [{ "target": "pan", "channel": 1, "controller": 10 }])" })
    {
        CAPTURE (pans);
        CHECK (lawOf (older (pans), saved) == te::PanLawLinear);
        CHECK (saved["panLaw"].toString() == "linear");
        CHECK (lawOf (saved, saved) == te::PanLawLinear); // and after saving and opening again
    }

    CHECK (lawOf (older (R"(, "pan": 0.0)"), saved) == te::PanLaw3dBSides);
    CHECK (saved["panLaw"].isVoid());
    CHECK (lawOf (saved, saved) == te::PanLaw3dBSides);
}

TEST_CASE ("migrate() guards the format version")
{
    auto make = [] (const juce::String& format, const juce::var& version)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("format", format);
        o->setProperty ("version", version);
        return juce::var (o);
    };

    SUBCASE ("current version passes")
    {
        auto json = make ("label-project", format::currentVersion);
        CHECK (format::migrate (json).wasOk());
    }

    SUBCASE ("other files are refused")
    {
        auto json = make ("something-else", 1);
        CHECK (format::migrate (json).failed());
    }

    SUBCASE ("a missing version is refused")
    {
        auto json = make ("label-project", juce::var());
        CHECK (format::migrate (json).failed());
    }

    SUBCASE ("every older version has a migration step up to the current one")
    {
        // Fails when currentVersion is bumped without a step in migrate() (CLAUDE.md: every
        // format change ships a migration).
        for (int v = 1; v < format::currentVersion; ++v)
        {
            CAPTURE (v);
            auto json = make ("label-project", v);
            CHECK (format::migrate (json).wasOk());
            CHECK ((int) json["version"] == format::currentVersion);
        }
    }

    SUBCASE ("a newer version is refused with an explanation")
    {
        auto json = make ("label-project", format::currentVersion + 1);
        const auto result = format::migrate (json);
        CHECK (result.failed());
        CHECK (result.getErrorMessage().contains ("newer"));
    }
}

TEST_CASE ("a missing audio file opens the song with a warning")
{
    TempFolder temp;
    auto song = makeSong (temp.dir);
    auto json = song->toJson();
    song->getBundle().getChildFile ("audio/a.wav").deleteFile();

    juce::StringArray warnings;
    juce::String error;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);

    REQUIRE (reopened != nullptr);
    CHECK (warnings.size() == 1);
    CHECK (warnings[0].contains ("audio/a.wav"));
    CHECK (te::getAudioTracks (reopened->getEdit()).size() == 2);
}
