// Finding a song's missing audio files (engine/daw/MissingFiles): what counts as missing, what may
// stand in for one, and putting it back where the song expects it.
#include "TestHelpers.h"
#include "daw/MissingFiles.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"

using namespace label;
using namespace label::test;

namespace
{
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Edit& edit = song->getEdit();
        juce::AudioFormatManager& formats = engine().getAudioFileFormatManager().readFormatManager;
        juce::File file = song->getAudioFolder().getChildFile ("Guitar " + juce::Uuid().toString() + ".wav");
        te::WaveAudioClip* clip = nullptr;

        Song()
        {
            song->getAudioFolder().createDirectory();
            writeSine (file, 2.0);
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            const auto at = [] (double s) { return tracktion::TimePosition::fromSeconds (s); };
            clip = track->insertWaveClip ("Riff", file, { { at (1.0), at (2.5) }, tracktion::TimeDuration::fromSeconds (0.25) }, false).get();
            REQUIRE (clip != nullptr);
            track->insertWaveClip ("Riff again", file, { { at (4.0), at (4.5) }, {} }, false);
        }
    };

    const std::atomic<bool> goOn { false };
}

TEST_CASE ("Missing files: listed once each, with the clips that play them and how much they need")
{
    Song s;
    CHECK (missingfiles::find (s.edit, s.song->getBundle()).empty());

    REQUIRE (s.file.deleteFile());
    const auto missing = missingfiles::find (s.edit, s.song->getBundle());
    REQUIRE (missing.size() == 1);
    CHECK (missing[0].file == s.file);
    CHECK (missing[0].clips.joinIntoString (",") == "Riff,Riff again");
    CHECK (missing[0].seconds == doctest::Approx (1.75).epsilon (0.01));
}

TEST_CASE ("Missing files: found by name in a folder's folders, long enough, and put back in the song")
{
    Song s;
    const auto away = s.temp.dir.getChildFile ("Old drive").getChildFile ("Takes");
    REQUIRE (away.createDirectory());
    // The same name, too short for what the song plays: passed over.
    const auto shorter = s.temp.dir.getChildFile ("A").getChildFile (s.file.getFileName());
    REQUIRE (shorter.getParentDirectory().createDirectory());
    writeSine (shorter, 0.5);
    const auto moved = away.getChildFile (s.file.getFileName());
    REQUIRE (s.file.moveFileTo (moved));

    const auto missing = missingfiles::find (s.edit, s.song->getBundle());
    REQUIRE (missing.size() == 1);
    const auto found = missingfiles::lookIn (s.temp.dir, missing, s.formats, goOn);
    REQUIRE (found.size() == 1);
    CHECK (found[0] == moved);

    const std::atomic<bool> stopped { true };
    CHECK (missingfiles::lookIn (s.temp.dir, missing, s.formats, stopped)[0] == juce::File());

    CHECK (missingfiles::putBack (missing[0], moved, s.song->getBundle()).wasOk());
    CHECK (s.file.existsAsFile());
    CHECK (s.file.hasIdenticalContentTo (moved)); // copied: the one found stays where it was
    CHECK (missingfiles::find (s.edit, s.song->getBundle()).empty());
}

TEST_CASE ("Missing files: what can't stand in for one is refused, and nothing is written over or outside the song")
{
    Song s;
    const auto other = s.temp.dir.getChildFile ("Another name.wav");
    writeSine (other, 3.0, 330.0);
    const auto text = s.temp.dir.getChildFile ("words.wav");
    REQUIRE (text.replaceWithText ("not audio"));
    const auto kept = s.temp.dir.getChildFile ("kept.wav");
    REQUIRE (s.file.moveFileTo (kept));
    const auto missing = missingfiles::find (s.edit, s.song->getBundle()).front();

    CHECK (missingfiles::canReplace (missing, other, s.formats).wasOk()); // another name is fine
    CHECK (missingfiles::canReplace (missing, text, s.formats).failed());

    // Cut off by a crash: refused by its header, before anything reads it as audio.
    juce::MemoryBlock bytes;
    REQUIRE (other.loadFileAsData (bytes));
    auto* data = static_cast<char*> (bytes.getData());
    size_t at = 12;
    while (std::memcmp (data + at, "data", 4) != 0)
        at += 8 + juce::ByteOrder::littleEndianInt (data + at + 4);
    std::memset (data + at + 4, 0, 4);
    const auto cut = s.temp.dir.getChildFile ("cut.wav");
    REQUIRE (cut.replaceWithData (bytes.getData(), bytes.getSize()));
    CHECK (missingfiles::canReplace (missing, cut, s.formats).getErrorMessage().contains ("cut off"));
    CHECK (missingfiles::canReplace (missing, other.withFileExtension ("flac"), s.formats).getErrorMessage().contains (".wav"));

    // There again by the time it's put back: left as it is.
    REQUIRE (kept.copyFileTo (s.file));
    CHECK (missingfiles::putBack (missing, other, s.song->getBundle()).wasOk());
    CHECK (s.file.hasIdenticalContentTo (kept));

    REQUIRE (s.file.deleteFile());
    CHECK (missingfiles::putBack (missing, other, s.temp.dir).failed()); // the song is elsewhere
    CHECK_FALSE (s.file.existsAsFile());
}

TEST_CASE ("Missing files: sounds on drum pads and in the sampler, by their track")
{
    Song s;
    auto track = s.edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (s.edit), nullptr);
    track->setName ("Vox");
    const auto plugin = instruments::create (s.edit, "sampler");
    instruments::appendUserPlugin (*track, plugin);
    auto* sampler = dynamic_cast<Sampler*> (plugin.get());
    REQUIRE (sampler != nullptr);
    auto sound = sampler->sound();
    sound.file = "audio/Ah.wav";
    sampler->setSound (sound, nullptr);

    auto kitTrack = s.edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (s.edit), nullptr);
    kitTrack->setName ("Kit");
    const auto kit = instruments::create (s.edit, "drums");
    instruments::appendUserPlugin (*kitTrack, kit);
    auto* drums = dynamic_cast<DrumSampler*> (kit.get());
    REQUIRE (drums != nullptr);
    auto pads = drums->pads();
    pads.front().file = "audio/Boom.wav";
    pads.front().name = "Boom";
    drums->setPads (pads, nullptr);

    const auto missing = missingfiles::find (s.edit, s.song->getBundle());
    REQUIRE (missing.size() == 2);
    CHECK (missing[0].file == s.song->getAudioFolder().getChildFile ("Ah.wav"));
    CHECK (missing[0].clips.joinIntoString (",") == "Vox");
    CHECK (missing[1].clips.joinIntoString (",") == "Kit: Boom");
}
