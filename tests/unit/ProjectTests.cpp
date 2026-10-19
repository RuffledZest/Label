#include "TestHelpers.h"
#include "daw/Project.h"

#include <thread>

using namespace label;
using namespace label::test;

TEST_CASE ("a new song starts untitled in the app's data folder")
{
    auto song = Project::createUntitled (engine());
    CHECK (song->isUntitled());
    CHECK (song->getName() == "Untitled");
    CHECK (song->getBundle().isAChildOf (Project::untitledFolder()));
    CHECK (song->getAudioFolder().isDirectory());
    CHECK (song->getCacheFolder().isDirectory());
    CHECK (song->save().failed()); // untitled: needs Save As
}

TEST_CASE ("importing copies audio into the song and leaves the original alone")
{
    TempFolder temp;
    const auto original = writeSine (temp.dir.getChildFile ("Kick.wav"), 1.0);
    auto song = Project::createUntitled (engine());

    juce::StringArray errors;
    const auto clips = song->importAudio ({ original }, nullptr, tracktion::TimePosition::fromSeconds (2.0), errors);

    REQUIRE (clips.size() == 1);
    CHECK (errors.isEmpty());
    CHECK (original.existsAsFile());
    CHECK (song->getAudioFolder().getChildFile ("Kick.wav").existsAsFile());
    CHECK (clips[0]->getSourceFileReference().getFile() == song->getAudioFolder().getChildFile ("Kick.wav"));
    CHECK (clips[0]->getPosition().getStart().inSeconds() == doctest::Approx (2.0));
    CHECK (clips[0]->getPosition().getLength().inSeconds() == doctest::Approx (1.0));

    auto tracks = te::getAudioTracks (song->getEdit());
    REQUIRE (tracks.size() == 1);
    CHECK (tracks[0]->getName() == "Kick");

    SUBCASE ("importing the same name twice doesn't overwrite")
    {
        song->importAudio ({ original }, nullptr, {}, errors);
        CHECK (song->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 2);
    }
}

TEST_CASE ("files that aren't audio are rejected with a message")
{
    TempFolder temp;
    const auto notAudio = temp.dir.getChildFile ("notes.wav");
    notAudio.replaceWithText ("definitely not a wave file");

    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    const auto clips = song->importAudio ({ notAudio }, nullptr, {}, errors);

    CHECK (clips.isEmpty());
    REQUIRE (errors.size() == 1);
    CHECK (errors[0].contains ("notes.wav"));
    CHECK (te::getAudioTracks (song->getEdit()).isEmpty());
}

TEST_CASE ("Save As moves an untitled song to the chosen folder")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    const auto untitledBundle = song->getBundle();
    juce::StringArray errors;
    song->importAudio ({ writeSine (temp.dir.getChildFile ("Pad.wav"), 1.0) }, nullptr, {}, errors);

    const auto target = temp.dir.getChildFile ("My Song");
    REQUIRE (song->saveAs (target).wasOk());

    const auto bundle = temp.dir.getChildFile ("My Song.label");
    CHECK (song->getBundle() == bundle);
    CHECK_FALSE (song->isUntitled());
    CHECK (song->getName() == "My Song");
    CHECK (bundle.getChildFile ("project.json").existsAsFile());
    CHECK (bundle.getChildFile ("audio/Pad.wav").existsAsFile());
    CHECK_FALSE (untitledBundle.exists()); // nothing left behind
    CHECK_FALSE (song->hasUnsavedChanges());

    SUBCASE ("clips now point into the new bundle")
    {
        auto* clip = te::getAudioTracks (song->getEdit())[0]->getClips()[0];
        auto* wave = dynamic_cast<te::WaveAudioClip*> (clip);
        REQUIRE (wave != nullptr);
        CHECK (wave->getSourceFileReference().getFile() == bundle.getChildFile ("audio/Pad.wav"));
    }

    SUBCASE ("edits mark it unsaved; Save clears that")
    {
        song->getEdit().tempoSequence.getTempo (0)->setBpm (140.0);
        CHECK (song->hasUnsavedChanges());
        CHECK (song->save().wasOk());
        CHECK_FALSE (song->hasUnsavedChanges());
    }

    SUBCASE ("reopening gives the same song")
    {
        juce::String error;
        juce::StringArray warnings;
        auto reopened = Project::open (engine(), bundle, error, warnings);
        REQUIRE (reopened != nullptr);
        CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (song->toJson()));
        CHECK_FALSE (reopened->hasUnsavedChanges());
    }

    SUBCASE ("Save As won't overwrite an existing song")
    {
        auto other = Project::createUntitled (engine());
        CHECK (other->saveAs (target).failed());
    }
}

TEST_CASE ("opening something that isn't a song fails clearly")
{
    TempFolder temp;
    juce::String error;
    juce::StringArray warnings;

    CHECK (Project::open (engine(), temp.dir, error, warnings) == nullptr);
    CHECK (error.contains ("project.json"));

    temp.dir.getChildFile ("project.json").replaceWithText ("{ not json");
    CHECK (Project::open (engine(), temp.dir, error, warnings) == nullptr);
    CHECK (error.contains ("damaged"));
}

TEST_CASE ("audio from another song is copied in when adopted (paste across songs)")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto track = song->getEdit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (song->getEdit()), nullptr);
    const auto outside = writeSine (temp.dir.getChildFile ("Elsewhere.wav"), 0.5);
    auto clip = track->insertWaveClip ("Elsewhere", outside, { { {}, tracktion::TimePosition::fromSeconds (0.5) }, {} }, false);
    REQUIRE (clip != nullptr);

    song->adoptClipAudio (*clip);

    CHECK (clip->getSourceFileReference().getFile() == song->getAudioFolder().getChildFile ("Elsewhere.wav"));
    CHECK (song->getAudioFolder().getChildFile ("Elsewhere.wav").existsAsFile());
}

TEST_CASE ("importing copies on a worker thread and places the clips afterwards")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    const auto tone = writeSine (temp.dir.getChildFile ("Long tone.wav"), 3.0);
    const auto text = temp.dir.getChildFile ("notes.wav");
    text.replaceWithText ("not audio");

    // The slow half off the message thread, as Session does it.
    std::vector<Project::PreparedImport> prepared;
    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    std::thread worker ([&] { prepared = Project::prepareImport ({ tone, text }, song->getAudioFolder(), song->getBundle(), formats); });
    worker.join();

    REQUIRE (prepared.size() == 2);
    CHECK (prepared[0].error.isEmpty());
    CHECK (prepared[0].source.isAChildOf (song->getAudioFolder()));
    CHECK (prepared[0].source.getSize() == tone.getSize());
    CHECK (prepared[0].seconds == doctest::Approx (3.0).epsilon (0.001));
    CHECK (prepared[1].error.contains ("notes.wav"));
    CHECK_FALSE (song->getAudioFolder().getChildFile ("notes.wav").exists()); // not copied

    // Nothing is in the song until it's placed.
    CHECK (te::getAudioTracks (song->getEdit()).isEmpty());

    juce::StringArray errors;
    const auto clips = song->placeImport (prepared, nullptr, tracktion::TimePosition::fromSeconds (1.0), errors);
    REQUIRE (clips.size() == 1);
    CHECK (errors.size() == 1);
    CHECK (clips[0]->getPosition().getStart().inSeconds() == doctest::Approx (1.0));
    CHECK (clips[0]->getPosition().getLength().inSeconds() == doctest::Approx (3.0).epsilon (0.001));
    CHECK (clips[0]->getTrack()->getName() == "Long tone");
}
