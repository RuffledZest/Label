// Audio clips that follow the song's tempo (time and pitch, step 2: docs/plan-time.md,
// daw/ClipTempo): their beats land on the song's beats however its tempo changes.
#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/ClipTempo.h"
#include "daw/Exporter.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A mono file of 1 ms clicks every `every` seconds, `seconds` long. With `loopBeats`, it
        carries loop data (an ACID chunk) saying it is that many beats long, as loop libraries do. */
    juce::File writeClicks (const juce::File& file, double seconds, double every, int loopBeats = 0, bool oneShot = false)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        b.clear();
        for (double t = 0.0; t < seconds - 1.0e-9; t += every)
            for (int i = 0; i < 48; ++i)
                b.setSample (0, (int) (t * rate) + i, 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / rate));

        std::unordered_map<juce::String, juce::String> metadata;
        if (loopBeats > 0)
            metadata = { { juce::WavAudioFormat::acidBeats, juce::String (loopBeats) },
                         { juce::WavAudioFormat::acidTempo, juce::String (60.0 * loopBeats / seconds) },
                         { juce::WavAudioFormat::acidNumerator, "4" },
                         { juce::WavAudioFormat::acidDenominator, "4" },
                         { juce::WavAudioFormat::acidStretch, "1" },
                         { juce::WavAudioFormat::acidOneShot, oneShot ? "1" : "0" } };

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1)
                                                       .withBitsPerSample (24).withMetadataValues (metadata));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    }

    /** Where the clicks in channel 0 start, in seconds: each where the level first passes 0.3. */
    std::vector<double> onsets (const juce::AudioBuffer<float>& audio)
    {
        std::vector<double> found;
        for (int i = 0; i < audio.getNumSamples(); ++i)
            if (std::abs (audio.getSample (0, i)) > 0.3f)
            {
                found.push_back (i / rate);
                i += (int) (0.1 * rate);
            }
        return found;
    }

    /** "0.600 1.200 ..." if every click is within 3 ms of `expected` (a stretcher smears a click's
        first samples a little), else the clicks found, so a failure shows them. */
    juce::String clicksAt (const std::vector<double>& found, std::initializer_list<double> expected)
    {
        juce::StringArray text;
        bool same = found.size() == expected.size();
        size_t i = 0;
        for (auto t : expected)
        {
            same = same && std::abs (found[i] - t) < 0.003;
            ++i;
        }
        for (auto t : same ? std::vector<double> (expected) : found)
            text.add (juce::String (t, 3));
        return text.joinIntoString (" ");
    }

    /** A song at `bpm` with one track playing `file` from 0 as recorded. */
    struct ClickSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::WaveAudioClip* clip = nullptr;

        ClickSong (double bpm, double fileSeconds, double every, int loopBeats = 0, bool oneShot = false)
        {
            auto& edit = song->getEdit();
            tempo::setBpm (edit, 0, bpm);
            auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            const auto file = writeClicks (temp.dir.getChildFile ("clicks.wav"), fileSeconds, every, loopBeats, oneShot);
            const tracktion::TimeRange range { {}, tracktion::TimePosition::fromSeconds (fileSeconds) };
            clip = track->insertWaveClip ("Clicks", file, { range, {} }, false).get();
            REQUIRE (clip != nullptr);
            playAsRecorded (*clip, range);
        }

        double length() const { return clip->getPosition().getLength().inSeconds(); }

        /** Waits for the stretched copy (made in the background), exports the song, and says
            where its clicks are when they're within 3 ms of `expected`. */
        juce::String render (std::initializer_list<double> expected)
        {
            REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (song->getEdit()); }, 30000));
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.sampleRate = rate;
            settings.tailSeconds = 0.0;
            bool done = false;
            juce::File written;
            exporter.start (song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
            REQUIRE (waitFor ([&] { return done; }, 30000));
            return clicksAt (onsets (readAudio (written)), expected);
        }
    };
}

TEST_CASE ("follow tempo: a 120 BPM loop plays on a 100 BPM song's beats, follows a tempo change, and stops following")
{
    ClickSong s (100.0, 2.0, 0.5); // four beats at 120
    CHECK (s.render ({ 0.000, 0.500, 1.000, 1.500 }) == "0.000 0.500 1.000 1.500"); // as recorded

    REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
    CHECK (cliptempo::follows (*s.clip));
    CHECK (cliptempo::bpmOf (*s.clip) == doctest::Approx (120.0));
    CHECK (s.length() == doctest::Approx (2.4)); // the same four beats, at 100
    CHECK (s.render ({ 0.000, 0.600, 1.200, 1.800 }) == "0.000 0.600 1.200 1.800");

    REQUIRE (tempo::setBpm (s.song->getEdit(), 0, 150.0).isEmpty());
    CHECK (s.length() == doctest::Approx (1.6));
    CHECK (s.render ({ 0.000, 0.400, 0.800, 1.200 }) == "0.000 0.400 0.800 1.200");

    REQUIRE (cliptempo::setFollows (*s.clip, false).isEmpty());
    CHECK_FALSE (cliptempo::follows (*s.clip));
    CHECK (s.length() == doctest::Approx (2.0)); // the whole file again, at its own speed
    CHECK (s.render ({ 0.000, 0.500, 1.000, 1.500 }) == "0.000 0.500 1.000 1.500");
}

TEST_CASE ("follow tempo: on with no tempo of its own, nothing changes until the song's tempo does")
{
    ClickSong s (120.0, 2.0, 0.5);
    REQUIRE (cliptempo::setFollows (*s.clip, true).isEmpty());
    CHECK (cliptempo::bpmOf (*s.clip) == doctest::Approx (120.0)); // the song's, where it starts
    CHECK (s.length() == doctest::Approx (2.0));

    REQUIRE (tempo::setBpm (s.song->getEdit(), 0, 60.0).isEmpty());
    CHECK (s.length() == doctest::Approx (4.0));
    CHECK (s.render ({ 0.000, 1.000, 2.000, 3.000 }) == "0.000 1.000 2.000 3.000");

    CHECK_FALSE (cliptempo::setFollows (*s.clip, true, 500.0).isEmpty()); // out of range
    CHECK_FALSE (cliptempo::setFollows (*s.clip, true, 25.0).isEmpty());
    CHECK (cliptempo::bpmOf (*s.clip) == doctest::Approx (120.0));
}

TEST_CASE ("follow tempo: a short hit gets exactly the tempo asked for; a library's one-shot doesn't follow")
{
    // A quarter-second hit (half a beat at 120): Tracktion's own setBpm would round it up to a beat.
    ClickSong hit (120.0, 0.25, 1.0);
    REQUIRE (cliptempo::setFollows (*hit.clip, true, 100.0).isEmpty());
    CHECK (cliptempo::bpmOf (*hit.clip) == doctest::Approx (100.0));
    CHECK (hit.length() == doctest::Approx (0.25 * 100.0 / 120.0));

    ClickSong oneShot (100.0, 0.5, 1.0, 1, true); // loop data, but marked a one-shot
    CHECK_FALSE (cliptempo::fileBpm (*oneShot.clip).has_value());
    CHECK_FALSE (cliptempo::followIfLoop (*oneShot.clip));
    CHECK (oneShot.length() == doctest::Approx (0.5));
}

TEST_CASE ("follow tempo: Normalize measures the part of the file the clip plays; an export doesn't wait on a missing file")
{
    // Silent for its first second, loud for its second (a 120 BPM file), in a 60 BPM song: at half
    // speed the clip is 4 s long, and its first 2 s play the file's silent first second.
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 60.0);
    auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
    juce::AudioBuffer<float> b (1, (int) (2 * rate));
    b.clear();
    for (int i = (int) rate; i < b.getNumSamples(); ++i)
        b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate));
    const auto file = temp.dir.getChildFile ("half.wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    const tracktion::TimeRange range { {}, tracktion::TimePosition::fromSeconds (2.0) };
    auto* clip = track->insertWaveClip ("Half", file, { range, {} }, false).get();
    REQUIRE (clip != nullptr);
    playAsRecorded (*clip, range);
    REQUIRE (cliptempo::setFollows (*clip, true, 120.0).isEmpty());
    CHECK (clip->getPosition().getLength().inSeconds() == doctest::Approx (4.0));
    CHECK (clipedits::peakDb (*clip).has_value()); // the whole file: its loud second too

    clip->setLength (tracktion::TimeDuration::fromSeconds (2.0), true);
    CHECK_FALSE (clipedits::peakDb (*clip).has_value()); // only the silent second: nothing to normalize

    // Its file gone: no stretched copy can come, and an export doesn't wait for one.
    REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (edit); }, 30000));
    clip->setLength (tracktion::TimeDuration::fromSeconds (3.0), true); // a new copy is needed
    file.moveFileTo (temp.dir.getChildFile ("gone.wav"));
    CHECK (waitFor ([&] { return clipedits::playbackCopiesReady (edit); }, 5000));
}

TEST_CASE ("follow tempo: a file with loop data follows when it comes in, and a saved song keeps it")
{
    ClickSong s (100.0, 2.0, 0.5, 4); // its loop data: 4 beats, so 120 BPM
    CHECK (cliptempo::fileBpm (*s.clip) == doctest::Approx (120.0));
    CHECK (cliptempo::followIfLoop (*s.clip));
    CHECK (s.length() == doctest::Approx (2.4));

    ClickSong plain (100.0, 2.0, 0.5);
    CHECK_FALSE (cliptempo::fileBpm (*plain.clip).has_value());
    CHECK_FALSE (cliptempo::followIfLoop (*plain.clip));
    CHECK (plain.length() == doctest::Approx (2.0));

    // Saved and opened again: it still follows, at its own tempo, and plays on the beats.
    const auto json = format::write (s.song->getEdit(), s.temp.dir);
    CHECK ((bool) json["tracks"][0]["clips"][0]["followTempo"]);
    CHECK ((double) json["tracks"][0]["clips"][0]["bpm"] == doctest::Approx (120.0));
    CHECK_FALSE (format::write (plain.song->getEdit(), plain.temp.dir)["tracks"][0]["clips"][0].hasProperty ("followTempo"));

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), s.temp.dir, warnings).wasOk());
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    CHECK (cliptempo::follows (*clip));
    CHECK (cliptempo::bpmOf (*clip) == doctest::Approx (120.0));
    CHECK (clip->getPosition().getLength().inSeconds() == doctest::Approx (2.4));

    // A song from before this step: the clip plays as recorded.
    auto older = json.clone();
    older["tracks"][0]["clips"][0].getDynamicObject()->removeProperty ("followTempo");
    auto opened = Project::createUntitled (engine());
    REQUIRE (format::read (older, opened->getEdit(), s.temp.dir, warnings).wasOk());
    auto* asRecorded = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (opened->getEdit())[0]->getClips()[0]);
    REQUIRE (asRecorded != nullptr);
    CHECK_FALSE (cliptempo::follows (*asRecorded));
}

TEST_CASE ("follow tempo: a long clip stays on the beat to its end (no drift from block to block)")
{
    // 30 s of clicks at 120 BPM in a 127.3 BPM song: each beat lasts 0.5 * 120 / 127.3 s there.
    // Rounding each block's input on its own drifted about 80 samples a second at this ratio
    // (Tracktion #473): over 30 s the last clicks came tens of milliseconds off.
    ClickSong s (127.3, 30.0, 0.5);
    REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
    REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (s.song->getEdit()); }, 60000));

    const auto out = s.temp.dir.getChildFile ("long.wav");
    Exporter exporter;
    Exporter::Settings settings;
    settings.bitDepth = 32;
    settings.sampleRate = rate;
    settings.tailSeconds = 0.0;
    bool done = false;
    juce::File written;
    exporter.start (s.song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
    REQUIRE (waitFor ([&] { return done; }, 120000));

    const auto found = onsets (readAudio (written));
    REQUIRE (found.size() == 60);
    double worst = 0.0;
    for (size_t i = 0; i < found.size(); ++i)
        worst = std::max (worst, std::abs (found[i] - i * 0.5 * 120.0 / 127.3));
    MESSAGE ("worst click off its beat: " << worst * 1000.0 << " ms");
    CHECK (worst < 0.003);
}

TEST_CASE ("follow tempo: in 6/8 (beats of an eighth) a loop still plays at the song's tempo")
{
    ClickSong s (120.0, 2.0, 0.5);
    tempo::setMeters (s.song->getEdit(), { { 0, 6 } }, 8);
    REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
    CHECK (s.length() == doctest::Approx (2.0));
    CHECK (s.render ({ 0.000, 0.500, 1.000, 1.500 }) == "0.000 0.500 1.000 1.500"); // its own tempo: as recorded

    REQUIRE (tempo::setBpm (s.song->getEdit(), 0, 100.0).isEmpty());
    CHECK (s.length() == doctest::Approx (2.4));
    CHECK (s.render ({ 0.000, 0.600, 1.200, 1.800 }) == "0.000 0.600 1.200 1.800");

    // Saved and opened again, its tempo is the same.
    const auto json = format::write (s.song->getEdit(), s.temp.dir);
    CHECK ((double) json["tracks"][0]["clips"][0]["bpm"] == doctest::Approx (120.0));
    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), s.temp.dir, warnings).wasOk());
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    CHECK (cliptempo::bpmOf (*clip) == doctest::Approx (120.0));
    CHECK (clip->getLoopInfo().getNumBeats() == doctest::Approx (8.0)); // eighths
    CHECK (clip->getPosition().getLength().inSeconds() == doctest::Approx (2.4));
}
