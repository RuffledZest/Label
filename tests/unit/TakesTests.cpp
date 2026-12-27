// Take folders: the comp maths, folders on tracks, recording into them, saving, and how a comp sounds.
#include "TestHelpers.h"
#include "daw/Exporter.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Recording.h"
#include "daw/SongEnd.h"
#include "daw/Takes.h"
#include <tracktion_engine/testing/tracktion_EnginePlayer.h>

namespace label::test
{

namespace
{
    takes::Take take (int id, double start, double end, double offset = 0)
    {
        return { id, {}, juce::File(), start, end, offset, 0 };
    }

    /** The comp as "take@start-end" pieces, for readable checks. */
    juce::String describe (const takes::Folder& f)
    {
        juce::StringArray parts;
        for (const auto& s : f.comp)
            parts.add (juce::String (s.take) + "@" + juce::String (s.start, 2) + "-" + juce::String (s.end, 2));
        return parts.joinIntoString (" ");
    }

    double rms (const juce::AudioBuffer<float>& audio, double from, double to, double rate)
    {
        const auto a = juce::jlimit (0, audio.getNumSamples(), (int) (from * rate));
        const auto b = juce::jlimit (0, audio.getNumSamples(), (int) (to * rate));
        return b > a ? (double) audio.getRMSLevel (0, a, b - a) : 0.0;
    }

    juce::File exportSong (te::Edit& edit, const juce::File& dest)
    {
        Exporter exporter;
        bool done = false;
        juce::Result result = juce::Result::ok();
        Exporter::Settings s;
        s.tailSeconds = 0.0;
        exporter.start (edit, s, dest, [] (float) {}, [&] (juce::Result r, juce::File) { result = r; done = true; });
        REQUIRE (waitFor ([&] { return done; }, 30000));
        REQUIRE_MESSAGE (result.wasOk(), result.getErrorMessage());
        return dest;
    }

    std::vector<te::WaveAudioClip*> wavesOn (te::AudioTrack& track)
    {
        std::vector<te::WaveAudioClip*> waves;
        for (auto* clip : track.getClips())
            if (auto* w = dynamic_cast<te::WaveAudioClip*> (clip))
                waves.push_back (w);
        std::sort (waves.begin(), waves.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        return waves;
    }
}

TEST_CASE ("swiping across a take makes it play there, only where it has audio")
{
    takes::Folder f;
    f.start = 0;
    f.end = 8;
    f.takes = { take (1, 0, 8), take (2, 0, 8), take (3, 2, 5) };
    f.comp = { { 0, 8, 1 } };

    takes::swipe (f, 2, 1, 3);
    CHECK (describe (f) == "1@0.00-1.00 2@1.00-3.00 1@3.00-8.00");

    // Take 3 has audio from 2 to 5 only: the swipe stops there.
    takes::swipe (f, 3, 0, 8);
    CHECK (describe (f) == "1@0.00-1.00 2@1.00-2.00 3@2.00-5.00 1@5.00-8.00");

    // Swiping the same take over its neighbour merges them.
    takes::swipe (f, 1, 1, 2);
    CHECK (describe (f) == "1@0.00-2.00 3@2.00-5.00 1@5.00-8.00");

    // Unknown takes change nothing.
    takes::swipe (f, 9, 0, 8);
    CHECK (describe (f) == "1@0.00-2.00 3@2.00-5.00 1@5.00-8.00");
}

TEST_CASE ("new takes play over their whole range; deleting one falls back to the next newest")
{
    takes::Folder f;
    const auto ids = takes::addTakes (f, { take (0, 0, 4), take (0, 0, 4) });
    REQUIRE (ids.size() == 2);
    CHECK (f.takes[0].name == "Take 1");
    CHECK (f.takes[1].name == "Take 2");
    CHECK (describe (f) == juce::String (ids[1]) + "@0.00-4.00");

    // A punch take over the middle.
    const auto punch = takes::addTakes (f, { take (0, 1.5, 2.5) });
    CHECK (f.takes.back().name == "Take 3");
    CHECK (describe (f) == juce::String (ids[1]) + "@0.00-1.50 " + juce::String (punch[0]) + "@1.50-2.50 " + juce::String (ids[1]) + "@2.50-4.00");

    takes::removeTake (f, ids[1]);
    CHECK (describe (f) == juce::String (ids[0]) + "@0.00-1.50 " + juce::String (punch[0]) + "@1.50-2.50 " + juce::String (ids[0]) + "@2.50-4.00");

    // The next take is "Take 4", even though there are two takes now.
    (void) takes::addTakes (f, { take (0, 3, 6) });
    CHECK (f.takes.back().name == "Take 4");
    CHECK (f.end == doctest::Approx (6.0));
}

TEST_CASE ("a folder trims and widens as far as its takes reach")
{
    takes::Folder f;
    (void) takes::addTakes (f, { take (0, 0, 6), take (0, 2, 4) });
    const auto older = f.takes[0].id, newer = f.takes[1].id;
    CHECK (describe (f) == juce::String (older) + "@0.00-2.00 " + juce::String (newer) + "@2.00-4.00 " + juce::String (older) + "@4.00-6.00");

    auto cut = takes::trimmed (f, 2.5, 5);
    CHECK (cut.start == doctest::Approx (2.5));
    CHECK (describe (cut) == juce::String (newer) + "@2.50-4.00 " + juce::String (older) + "@4.00-5.00");

    // Widening again continues the take at each edge, but no further than the takes go.
    auto wide = takes::trimmed (cut, -3, 9);
    CHECK (wide.start == doctest::Approx (0.0));
    CHECK (wide.end == doctest::Approx (6.0));
    CHECK (describe (wide) == "-1@0.00-2.00 " + juce::String (newer) + "@2.00-4.00 " + juce::String (older) + "@4.00-6.00");

    auto moved = takes::shifted (f, 10);
    CHECK (moved.start == doctest::Approx (10.0));
    CHECK (moved.takes[1].start == doctest::Approx (12.0));
    CHECK (moved.comp[1].start == doctest::Approx (12.0));
}

TEST_CASE ("the clips that play a comp crossfade at every join")
{
    takes::Folder f;
    f.start = 0;
    f.end = 6;
    f.takes = { take (1, 0, 6, 10.0), take (2, 0, 6, 20.0), take (3, 3, 4) };
    f.comp = { { 0, 2, 1 }, { 2, 3, 2 }, { 3, 4, 3 }, { 4, 6, 1 } };

    const auto clips = takes::plan (f);
    REQUIRE (clips.size() == 4);
    constexpr auto xf = takes::crossfadeSeconds;

    // Both sides have audio at 2 s: the crossfade is centred on the join.
    CHECK (clips[0].end == doctest::Approx (2 + xf / 2));
    CHECK (clips[1].start == doctest::Approx (2 - xf / 2));
    CHECK (clips[0].fadeOut == doctest::Approx (xf));
    CHECK (clips[1].fadeIn == doctest::Approx (xf));
    CHECK (clips[0].fadeIn == 0.0); // the folder's start is as recorded

    // Take 3 starts exactly at 3 s, so take 2 covers the whole crossfade after the join.
    CHECK (clips[2].start == doctest::Approx (3.0));
    CHECK (clips[1].end == doctest::Approx (3 + xf));
    CHECK (clips[1].fadeOut == doctest::Approx (xf));

    // Each clip reads its take's audio at the right place.
    CHECK (clips[1].offset == doctest::Approx (20.0 + 2 - xf / 2));
    // Take 3 ends exactly at 4 s: take 1 starts early enough to cover the crossfade before it.
    CHECK (clips[2].end == doctest::Approx (4.0));
    CHECK (clips[3].start == doctest::Approx (4 - xf));
    CHECK (clips[3].offset == doctest::Approx (10.0 + 4 - xf));
    CHECK (clips[3].end == doctest::Approx (6.0));
    CHECK (clips[3].fadeOut == 0.0);
}

TEST_CASE ("a folder on a track plays its comp as clips, saves, reopens and undoes")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.ensureNumberOfAudioTracks (1);
    auto& track = *te::getAudioTracks (edit)[0];

    const auto quiet = writeSine (song->getAudioFolder().getChildFile ("Quiet.wav"), 4.0, 440.0, 0.1f);
    const auto loud = writeSine (song->getAudioFolder().getChildFile ("Loud.wav"), 4.0, 440.0, 0.6f);

    takes::Folder f;
    f.id = takes::newId (edit);
    f.name = "Vocal";
    (void) takes::addTakes (f, { { 0, {}, quiet, 1.0, 5.0, 0, 0 }, { 0, {}, loud, 1.0, 5.0, 0, 0 } });
    takes::swipe (f, f.takes[0].id, 3.0, 5.0); // loud from 1 to 3, quiet from 3 to 5

    edit.getUndoManager().beginNewTransaction();
    takes::store (track, f, &edit.getUndoManager());

    auto waves = wavesOn (track);
    REQUIRE (waves.size() == 2);
    CHECK (takes::folderIdOf (*waves[0]) == f.id);
    CHECK (waves[0]->getSourceFileReference().getFile() == loud);
    CHECK (waves[1]->getSourceFileReference().getFile() == quiet);
    CHECK (waves[0]->getFadeOut().inSeconds() == doctest::Approx (takes::crossfadeSeconds));

    // How it sounds: loud, then quiet, with no gap at the join.
    edit.getTransport().ensureContextAllocated();
    double exportRate = 0;
    const auto audio = readAudio (exportSong (edit, temp.dir.getChildFile ("comp.wav")), &exportRate);
    CHECK (rms (audio, 1.5, 2.5, exportRate) == doctest::Approx (0.6 / std::sqrt (2.0)).epsilon (0.05));
    CHECK (rms (audio, 3.5, 4.5, exportRate) == doctest::Approx (0.1 / std::sqrt (2.0)).epsilon (0.05));
    CHECK (rms (audio, 2.995, 3.005, exportRate) > 0.05);
    CHECK (rms (audio, 0.2, 0.8, exportRate) < 0.001);

    // project.json keeps the folder (not its clips) and rebuilds the same comp.
    const auto json = format::write (edit, song->getBundle());
    const auto& saved = *json["tracks"][0]["takeFolders"].getArray();
    REQUIRE (saved.size() == 1);
    CHECK (json["tracks"][0]["clips"].size() == 0);
    CHECK (saved[0]["takes"][0]["source"].toString() == "audio/Quiet.wav");

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), song->getBundle(), warnings).wasOk());
    CHECK (warnings.isEmpty());
    auto& again = *te::getAudioTracks (reopened->getEdit())[0];
    const auto folders = takes::foldersOf (again);
    REQUIRE (folders.size() == 1);
    CHECK (folders[0].comp.size() == f.comp.size());
    CHECK (folders[0].takes[1].file == loud);
    CHECK (wavesOn (again).size() == 2);

    // Flatten leaves the comp as ordinary clips; undo brings the folder back.
    edit.getUndoManager().beginNewTransaction();
    takes::flatten (edit, f.id, &edit.getUndoManager());
    CHECK (takes::foldersOf (track).empty());
    CHECK (wavesOn (track).size() == 2);
    CHECK (takes::folderIdOf (*wavesOn (track)[0]).isEmpty());

    edit.getUndoManager().undo();
    CHECK (takes::foldersOf (track).size() == 1);
    CHECK (takes::folderIdOf (*wavesOn (track)[0]) == f.id);

    // Undoing the store takes the folder and its clips away.
    edit.getUndoManager().undo();
    CHECK (takes::foldersOf (track).empty());
    CHECK (wavesOn (track).empty());
}

TEST_CASE ("a take copied to a new track plays whole there, with the track's mix, and stays in its folder")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.ensureNumberOfAudioTracks (1);
    auto& track = *te::getAudioTracks (edit)[0];
    track.setName ("Lead");
    track.getVolumePlugin()->setVolumeDb (-6.0f);
    const auto quiet = writeSine (song->getAudioFolder().getChildFile ("Quiet.wav"), 5.0, 440.0, 0.1f);
    const auto loud = writeSine (song->getAudioFolder().getChildFile ("Loud.wav"), 5.0, 440.0, 0.6f);

    // The first take is heard only from 3 on; the copy has all of it, from where it starts in its file.
    takes::Folder f;
    f.id = takes::newId (edit);
    f.name = "Vocal";
    (void) takes::addTakes (f, { { 0, {}, quiet, 1.0, 5.0, 0.5, -2 }, { 0, {}, loud, 1.0, 5.0, 0, 0 } });
    takes::swipe (f, f.takes[0].id, 3.0, 5.0);
    auto& um = edit.getUndoManager();
    um.beginNewTransaction();
    takes::store (track, f, &um);

    um.beginNewTransaction();
    juce::String error;
    auto* copy = takes::copyToNewTrack (track, f, f.takes[0].id, error, &um);
    REQUIRE (copy != nullptr);
    CHECK (te::getAudioTracks (edit).indexOf (copy) == 1);
    CHECK (copy->getName() == "Lead 2");
    CHECK (copy->getVolumePlugin()->getVolumeDb() == doctest::Approx (-6.0).epsilon (0.01));
    CHECK (takes::foldersOf (*copy).empty());
    const auto waves = wavesOn (*copy);
    REQUIRE (waves.size() == 1);
    CHECK (takes::folderIdOf (*waves[0]).isEmpty());
    CHECK (waves[0]->getSourceFileReference().getFile() == quiet);
    CHECK (waves[0]->getPosition().getStart().inSeconds() == doctest::Approx (1.0));
    CHECK (waves[0]->getPosition().getEnd().inSeconds() == doctest::Approx (5.0));
    CHECK (waves[0]->getPosition().getOffset().inSeconds() == doctest::Approx (0.5));
    CHECK (waves[0]->getGainDB() == doctest::Approx (-2.0));

    // The folder is as it was, and one undo takes the new track away.
    REQUIRE (takes::foldersOf (track).size() == 1);
    CHECK (takes::foldersOf (track)[0].comp.size() == 2);
    CHECK (takes::foldersOf (track)[0].takes.size() == 2);
    CHECK (wavesOn (track).size() == 2);
    um.undo();
    CHECK (te::getAudioTracks (edit).size() == 1);
    CHECK (wavesOn (track).size() == 2);

    // A folder trimmed so that it no longer reaches the take: the copy still has the whole take.
    auto trimmed = f;
    trimmed.end = 3.0;
    trimmed.comp = { { 1.0, 3.0, f.takes[1].id } };
    trimmed.takes[0].start = 3.5;
    um.beginNewTransaction();
    auto* whole = takes::copyToNewTrack (track, trimmed, f.takes[0].id, error, &um);
    REQUIRE (whole != nullptr);
    REQUIRE (wavesOn (*whole).size() == 1);
    CHECK (wavesOn (*whole)[0]->getPosition().getStart().inSeconds() == doctest::Approx (3.5));
    CHECK (wavesOn (*whole)[0]->getPosition().getEnd().inSeconds() == doctest::Approx (5.0));
    um.undo();

    CHECK (takes::copyToNewTrack (track, f, 99, error, &um) == nullptr);
    CHECK (te::getAudioTracks (edit).size() == 1);
}

TEST_CASE ("recording over a clip makes a folder; the old clip is kept as a take")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.ensureNumberOfAudioTracks (1);
    auto& track = *te::getAudioTracks (edit)[0];

    const auto first = writeSine (song->getAudioFolder().getChildFile ("Audio 1 Take 1.wav"), 6.0);
    const auto second = writeSine (song->getAudioFolder().getChildFile ("Audio 1 Take 2.wav"), 2.0);
    auto old = track.insertWaveClip ("Audio 1 Take 1", first, { { tracktion::TimePosition::fromSeconds (0.0), tracktion::TimePosition::fromSeconds (6.0) }, {} }, false);

    // A recording on empty space stays a clip.
    const auto lone = writeSine (song->getAudioFolder().getChildFile ("Audio 1 Take 3.wav"), 1.0);
    auto elsewhere = track.insertWaveClip ("Audio 1 Take 3", lone, { { tracktion::TimePosition::fromSeconds (10.0), tracktion::TimePosition::fromSeconds (11.0) }, {} }, false);
    CHECK (takes::addRecording (track, *elsewhere, nullptr).isEmpty());
    CHECK (track.getClips().size() == 2);

    // A punch from 2 to 4 over the first clip.
    auto punched = track.insertWaveClip ("Audio 1 Take 2", second, { { tracktion::TimePosition::fromSeconds (2.0), tracktion::TimePosition::fromSeconds (4.0) }, {} }, false);
    const auto id = takes::addRecording (track, *punched, nullptr);
    REQUIRE (id.isNotEmpty());

    const auto folder = takes::findFolder (edit, id);
    REQUIRE (folder.has_value());
    REQUIRE (folder->takes.size() == 2);
    CHECK (folder->takes[0].name == "Audio 1 Take 1");
    CHECK (folder->takes[1].name == "Take 2");
    CHECK (folder->start == doctest::Approx (0.0));
    CHECK (folder->end == doctest::Approx (6.0));
    const auto a = juce::String (folder->takes[0].id), b = juce::String (folder->takes[1].id);
    CHECK (describe (*folder) == a + "@0.00-2.00 " + b + "@2.00-4.00 " + a + "@4.00-6.00");
    juce::ignoreUnused (old);

    // Three clips play it (old, punch, old) and the lone take is untouched.
    int inFolder = 0;
    for (auto* w : wavesOn (track))
        inFolder += takes::folderIdOf (*w) == id ? 1 : 0;
    CHECK (inFolder == 3);
    CHECK (wavesOn (track).size() == 4);

    // Recording over the folder again adds a take to it, not a second folder.
    const auto third = writeSine (song->getAudioFolder().getChildFile ("Audio 1 Take 4.wav"), 8.0);
    auto over = track.insertWaveClip ("Audio 1 Take 4", third, { { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (7.0) }, {} }, false);
    CHECK (takes::addRecording (track, *over, nullptr) == id);
    const auto grown = takes::findFolder (edit, id);
    REQUIRE (grown.has_value());
    CHECK (grown->takes.size() == 3);
    CHECK (grown->end == doctest::Approx (7.0));
    CHECK (takes::foldersOf (track).size() == 1);
}

TEST_CASE ("loop recording over a range makes one take per pass")
{
    te::test_utilities::EnginePlayer player (engine(), { .sampleRate = 44100.0, .blockSize = 512, .inputChannels = 1, .outputChannels = 2,
                                                         .inputNames = {}, .outputNames = {} });
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.ensureNumberOfAudioTracks (1);
    auto& transport = edit.getTransport();
    transport.ensureContextAllocated();
    edit.dispatchPendingUpdatesSynchronously();

    auto& track = *te::getAudioTracks (edit)[0];
    const auto inputs = recording::describeInputs (edit);
    REQUIRE (inputs.size() >= 1);
    REQUIRE (recording::setInput (track, inputs[0]["id"].toString()));
    REQUIRE (recording::setArmed (track, true));
    edit.dispatchPendingUpdatesSynchronously();

    songend::setRange (edit, juce::Range<double> (1.0, 3.5));
    songend::setLooping (edit, true);
    songend::sync (edit);
    REQUIRE (songend::isLoopRecording (edit));
    CHECK (transport.getLoopRange().getStart().inSeconds() == doctest::Approx (1.0));
    CHECK_FALSE (edit.recordingPunchInOut.get());

    // A different level each pass, so each take can be told apart: 2.5 s passes, 6 s of input.
    transport.looping = true;
    transport.record (false);
    REQUIRE (transport.isRecording());

    const int block = 2205;
    for (int done = 0; done < (int) (6.0 * 44100); done += block)
    {
        const auto pass = (int) ((double) done / 44100.0 / 2.5);
        juce::AudioBuffer<float> part (1, block);
        for (int i = 0; i < block; ++i)
            part.setSample (0, i, (0.2f + 0.2f * (float) pass) * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (done + i) / 44100.0));
        player.process (part);
        songend::sync (edit);
    }

    transport.stop (false, true);
    REQUIRE (track.getClips().size() == 1);
    auto* recorded = dynamic_cast<te::WaveAudioClip*> (track.getClips()[0]);
    REQUIRE (recorded != nullptr);

    const auto id = takes::addRecording (track, *recorded, nullptr);
    REQUIRE (id.isNotEmpty());
    const auto folder = takes::findFolder (edit, id);
    REQUIRE (folder.has_value());
    CHECK (folder->start == doctest::Approx (1.0).epsilon (0.01));
    CHECK (folder->end == doctest::Approx (3.5).epsilon (0.01));
    REQUIRE (folder->takes.size() == 3); // two whole passes and the one stopped part-way
    CHECK (folder->takes[2].end < folder->takes[1].end);

    // Each take holds its own pass.
    for (size_t i = 0; i < 2; ++i)
    {
        CAPTURE (i);
        double rate = 0;
        const auto audio = readAudio (folder->takes[i].file, &rate);
        const auto at = folder->takes[i].offset;
        CHECK (rms (audio, at + 0.5, at + 1.5, rate) == doctest::Approx ((0.2 + 0.2 * (double) i) / std::sqrt (2.0)).epsilon (0.1));
    }

    // The newest take plays where it has audio, the one before it after that.
    CHECK (folder->comp.front().take == folder->takes[2].id);
    CHECK (folder->comp.back().take == folder->takes[1].id);

    recording::setArmed (track, false);
    (void) recording::setInput (track, {});
}

TEST_CASE ("the range and punch are saved with the song and set the transport")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto& transport = edit.getTransport();

    CHECK_FALSE (songend::rangeOf (edit).has_value());
    songend::setRange (edit, juce::Range<double> (2.0, 2.1)); // shorter than any range
    CHECK_FALSE (songend::rangeOf (edit).has_value());

    songend::setRange (edit, juce::Range<double> (2.0, 6.0));
    songend::setPunch (edit, true);
    songend::setLooping (edit, false);
    songend::sync (edit);
    CHECK (transport.getLoopRange().getStart().inSeconds() == doctest::Approx (2.0));
    CHECK (transport.getLoopRange().getEnd().inSeconds() == doctest::Approx (6.0));
    CHECK (edit.recordingPunchInOut.get());
    CHECK_FALSE (songend::isLoopRecording (edit));

    // Looping on: loop recording instead (Tracktion can't loop and punch at once).
    songend::setLooping (edit, true);
    songend::sync (edit);
    CHECK_FALSE (edit.recordingPunchInOut.get());
    CHECK (transport.looping.get());

    const auto json = format::write (edit, song->getBundle());
    CHECK (json["playback"]["range"]["start"] == juce::var (2.0));
    CHECK ((bool) json["playback"]["punch"]);

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), song->getBundle(), warnings).wasOk());
    CHECK (songend::rangeOf (reopened->getEdit())->getEnd() == doctest::Approx (6.0));
    CHECK (songend::isPunchOn (reopened->getEdit()));

    // No range: looping covers the whole song again.
    songend::setRange (edit, std::nullopt);
    songend::sync (edit);
    CHECK (transport.getLoopRange().getStart().inSeconds() == 0.0);
    CHECK_FALSE (edit.recordingPunchInOut.get());
}

} // namespace label::test
