// Quantize for audio (engine/daw/AudioQuantize): recorded hits land on the grid, measured in what is
// exported, and several clips move as one.
#include "TestHelpers.h"
#include "daw/AudioQuantize.h"
#include "daw/ClipEdits.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Exporter.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/Tempo.h"
#include "daw/Transients.h"
#include "daw/WarpMarkers.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** Short clicks at these times, `gain` loud. */
    juce::AudioBuffer<float> clicksAt (const std::vector<double>& times, double seconds, float gain = 0.9f)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        b.clear();
        for (const auto t : times)
            for (int i = 0; i < 96; ++i)
                b.setSample (0, (int) (t * rate) + i, gain * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / rate));
        return b;
    }

    /** A song at 120 BPM (a beat is 0.5 s), a track for each clip, all from `start`. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());

        Song() { tempo::setBpm (edit(), 0, 120.0); }

        te::Edit& edit() { return song->getEdit(); }

        te::WaveAudioClip* add (const juce::AudioBuffer<float>& audio, double start = 0.0)
        {
            const auto file = temp.dir.getNonexistentChildFile ("audio", ".wav");
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
            auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
            REQUIRE (writer != nullptr);
            writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            writer.reset();

            auto* track = edit().insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit()), nullptr).get();
            const auto from = tracktion::TimePosition::fromSeconds (start);
            const tracktion::TimeRange range { from, from + tracktion::TimeDuration::fromSeconds (audio.getNumSamples() / rate) };
            auto* clip = track->insertWaveClip ("Audio", file, { range, {} }, false).get();
            REQUIRE (clip != nullptr);
            playAsRecorded (*clip, range);
            return clip;
        }

        /** The hits found in the clip's file, as the app finds them. */
        audioquantize::Source heard (te::WaveAudioClip* clip)
        {
            auto result = transients::listen (clip->getOriginalFile(), engine().getAudioFileFormatManager().readFormatManager);
            CHECK (result.read);
            return { clip, result.times };
        }

        /** Where the exported song's clicks start. */
        std::vector<double> onsets()
        {
            REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (edit()); }, 30000));
            const auto out = temp.dir.getNonexistentChildFile ("out", ".wav");
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.sampleRate = rate;
            settings.tailSeconds = 0.0;
            bool done = false;
            juce::File written;
            exporter.start (edit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
            REQUIRE (waitFor ([&] { return done; }, 30000));

            const auto audio = readAudio (written);
            std::vector<double> found;
            for (int i = 0; i < audio.getNumSamples(); ++i)
                if (std::abs (audio.getSample (0, i)) > 0.2f)
                {
                    found.push_back (i / rate);
                    i += (int) (0.06 * rate);
                }
            return found;
        }
    };

    /** "same" if each is within `tolerance` of `wanted`, else what was found. */
    juce::String compare (const std::vector<double>& found, const std::vector<double>& wanted, double tolerance = 0.004)
    {
        bool same = found.size() == wanted.size();
        for (size_t i = 0; same && i < wanted.size(); ++i)
            same = std::abs (found[i] - wanted[i]) < tolerance;
        if (same)
            return "same";
        juce::StringArray f, w;
        for (auto t : found) f.add (juce::String (t, 4));
        for (auto t : wanted) w.add (juce::String (t, 4));
        return f.joinIntoString (" ") + " (wanted " + w.joinIntoString (" ") + ")";
    }

    const std::vector<double> loose { 0.53, 0.97, 1.54, 2.02, 2.46, 3.05 };
}

TEST_CASE ("quantize audio: loose hits land on the grid in the export, and undo puts them back")
{
    Song s;
    auto* clip = s.add (clicksAt (loose, 4.0));
    const std::vector sources { s.heard (clip) };
    REQUIRE (sources[0].hits.size() == loose.size());

    const auto moves = audioquantize::plan (sources, 1.0, 1.0);
    REQUIRE (moves.size() == loose.size());
    CHECK (audioquantize::furthest (s.edit(), moves) == doctest::Approx (0.05).epsilon (0.1));

    auto& um = s.edit().getUndoManager();
    um.beginNewTransaction ("Quantize Audio");
    CHECK (audioquantize::apply (*clip, moves).isEmpty());
    CHECK (compare (s.onsets(), { 0.5, 1.0, 1.5, 2.0, 2.5, 3.0 }) == "same");
    CHECK (clip->getPosition().getLength().inSeconds() == doctest::Approx (4.0));

    // On the grid now: the same again moves nothing.
    CHECK (audioquantize::furthest (s.edit(), audioquantize::plan (sources, 1.0, 1.0)) < 0.001);

    um.undo();
    CHECK_FALSE (warp::isOn (*clip));
    CHECK (compare (s.onsets(), loose) == "same");
}

TEST_CASE ("quantize audio: half strength goes half of the way")
{
    Song s;
    auto* clip = s.add (clicksAt (loose, 4.0));
    CHECK (audioquantize::apply (*clip, audioquantize::plan ({ s.heard (clip) }, 1.0, 0.5)).isEmpty());
    CHECK (compare (s.onsets(), { 0.515, 0.985, 1.52, 2.01, 2.48, 3.025 }) == "same");
}

TEST_CASE ("quantize audio: of two hits by one line the closer goes there, the other keeps its distance")
{
    Song s;
    auto* clip = s.add (clicksAt ({ 0.5, 0.93, 1.03, 1.5 }, 3.0)); // a grace note before the second beat
    const auto moves = audioquantize::plan ({ s.heard (clip) }, 1.0, 1.0);
    CHECK (moves.size() == 3);
    CHECK (audioquantize::apply (*clip, moves).isEmpty());
    const auto found = s.onsets();
    REQUIRE (found.size() == 4);
    CHECK (found[2] == doctest::Approx (1.0).epsilon (0.005));
    CHECK (found[2] - found[1] == doctest::Approx (0.1).epsilon (0.1));
}

TEST_CASE ("quantize audio: clips on several tracks move as one, whichever heard the hit")
{
    Song s;
    // A close microphone with two of the hits, and an overhead with all of them, quieter and 5 ms later.
    std::vector<double> later;
    for (auto t : loose)
        later.push_back (t + 0.005);
    auto* close = s.add (clicksAt ({ loose[0], loose[2] }, 4.0));
    auto* overhead = s.add (clicksAt (later, 4.0, 0.4f));

    const std::vector sources { s.heard (close), s.heard (overhead) };
    const auto moves = audioquantize::plan (sources, 1.0, 1.0);
    CHECK (moves.size() == loose.size()); // a hit both heard is one
    CHECK (audioquantize::apply (*close, moves).isEmpty());
    CHECK (audioquantize::apply (*overhead, moves).isEmpty());

    // The same moments of both files play together all along, as they were recorded.
    for (double t = 0.1; t < 3.9; t += 0.1)
        CHECK (warp::atOf (*close, t) == doctest::Approx (warp::atOf (*overhead, t)).epsilon (0.0005));
}

TEST_CASE ("quantize audio: a trimmed clip in the middle of the song, at a speed of its own")
{
    Song s;
    auto* clip = s.add (clicksAt ({ 0.2, 0.75, 1.28, 1.74, 2.26 }, 3.0), 2.0);
    REQUIRE (clipstretch::setSpeed (*clip, 1.25).isEmpty());
    clip->setStart (tracktion::TimePosition::fromSeconds (2.3), true, false); // the first hit is trimmed away
    const auto before = s.onsets();
    REQUIRE (before.size() == 4);

    const auto moves = audioquantize::plan ({ s.heard (clip) }, 0.25, 1.0); // sixteenths: every 0.125 s
    CHECK (moves.size() == 4);
    CHECK (audioquantize::apply (*clip, moves).isEmpty());

    std::vector<double> wanted;
    for (auto t : before)
        wanted.push_back (std::round (t / 0.125) * 0.125);
    CHECK (compare (s.onsets(), wanted) == "same");
}

TEST_CASE ("quantize audio: warp markers already there stay, moved with the audio around them")
{
    Song s;
    auto* clip = s.add (clicksAt ({ 0.55, 1.55 }, 3.0));
    REQUIRE (std::holds_alternative<int> (warp::add (*clip, 1.05))); // halfway, where nothing plays
    CHECK (audioquantize::apply (*clip, audioquantize::plan ({ s.heard (clip) }, 1.0, 1.0)).isEmpty());
    const auto markers = warp::markersOf (*clip);
    REQUIRE (markers.size() == 3);
    CHECK (markers[1].source == doctest::Approx (1.05));
    CHECK (markers[1].at == doctest::Approx (1.0).epsilon (0.005)); // both hits went 50 ms earlier, and so did it
}

TEST_CASE ("quantize audio: a bar's line counts where the grid doesn't divide it, and refusals say why")
{
    Song s;
    tempo::setMeters (s.edit(), { { 0.0, 7 } }, 8); // 7/8: a bar is 3.5 quarter notes, 1.75 s at 120
    auto* clip = s.add (clicksAt ({ 0.02, 1.02, 1.77, 2.72 }, 4.0));
    const auto moves = audioquantize::plan ({ s.heard (clip) }, 1.0, 1.0);
    REQUIRE (moves.size() == 4);
    CHECK (moves[1].to == doctest::Approx (4.0));  // beats are eighths
    CHECK (moves[2].to == doctest::Approx (7.0));  // the second bar, not a quarter note after the last line
    CHECK (moves[3].to == doctest::Approx (11.0)); // counted from it

    CHECK (audioquantize::problemWith (*clip).isEmpty());
    clip->setIsReversed (true);
    CHECK (audioquantize::problemWith (*clip).contains ("reversed"));
    CHECK (audioquantize::plan ({ { clip, {} } }, 1.0, 1.0).empty());
}
