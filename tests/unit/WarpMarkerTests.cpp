// Warp markers (time and pitch, step 5: docs/plan-time.md): a moment of a clip's file pinned to a
// point on the clip, the audio between markers stretched to meet them. Tracktion's warp time with
// patch 0007 (patches/README.md): played in real time, each stretch of the file between markers
// lands where the markers say, to a fraction of a millisecond.
#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/ClipTempo.h"
#include "daw/Exporter.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    juce::File writeWav (const juce::File& file, const juce::AudioBuffer<float>& b)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    }

    /** 1 ms clicks every `every` seconds, `seconds` long. */
    juce::AudioBuffer<float> clicks (double seconds, double every)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        b.clear();
        for (double t = 0.0; t < seconds - 1.0e-9; t += every)
            for (int i = 0; i < 48; ++i)
                b.setSample (0, (int) (t * rate) + i, 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / rate));
        return b;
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

    juce::String text (const std::vector<double>& times)
    {
        juce::StringArray s;
        for (auto t : times)
            s.add (juce::String (t, 4));
        return s.joinIntoString (" ");
    }

    /** "same" if each click is within 3 ms of `expected`, else what was found. */
    juce::String clicksAt (const std::vector<double>& found, std::vector<double> expected)
    {
        bool same = found.size() == expected.size();
        for (size_t i = 0; same && i < expected.size(); ++i)
            same = std::abs (found[i] - expected[i]) < 0.003;
        return same ? "same" : text (found) + " (wanted " + text (expected) + ")";
    }

    /** Where each click of a file with clicks every `every` s lands once warped by `markers`
        (source -> clip seconds, in order, from 0 -> 0): the map between them, linear. */
    std::vector<double> warped (std::vector<std::pair<double, double>> markers, double every, double length)
    {
        std::vector<double> out;
        for (double src = 0.0; src < length - 1.0e-9; src += every)
            for (size_t i = 1; i < markers.size(); ++i)
                if (src < markers[i].first)
                {
                    const auto [s0, w0] = markers[i - 1];
                    const auto [s1, w1] = markers[i];
                    out.push_back (w0 + (src - s0) * (w1 - w0) / (s1 - s0));
                    break;
                }
        return out;
    }

    juce::AudioBuffer<float> tone (double seconds, double hz)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
        return b;
    }

    /** The tone's frequency between `from` and `to` seconds, from its rising zero crossings. */
    double frequency (const juce::AudioBuffer<float>& audio, double from, double to)
    {
        double first = -1.0, last = -1.0;
        int crossings = 0;
        for (int i = (int) (from * rate) + 1; i < (int) (to * rate) && i < audio.getNumSamples(); ++i)
        {
            const auto a = audio.getSample (0, i - 1), b = audio.getSample (0, i);
            if (a < 0.0f && b >= 0.0f)
            {
                const auto at = (i - 1 + a / (a - b)) / rate;
                if (first < 0.0) first = at;
                else ++crossings;
                last = at;
            }
        }
        return crossings > 0 ? crossings / (last - first) : 0.0;
    }

    tracktion::TimePosition at (double seconds) { return tracktion::TimePosition::fromSeconds (seconds); }

    /** Warp time on, the clip following the song's tempo at the song's 120 BPM and played in real
        time: the only way Tracktion plays warp markers (the rendered copy ignores them). */
    te::WarpTimeManager& warpOn (te::WaveAudioClip& clip)
    {
        REQUIRE (cliptempo::setFollows (clip, true, 120.0).isEmpty());
        clip.setUsesProxy (false);
        clip.setWarpTime (true);
        return clip.getWarpTimeManager();
    }

    /** A song at 120 BPM with one track playing `audio` from 0 as recorded. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::WaveAudioClip* clip = nullptr;

        explicit Song (const juce::AudioBuffer<float>& audio)
        {
            auto& edit = song->getEdit();
            tempo::setBpm (edit, 0, 120.0);
            auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            const auto file = writeWav (temp.dir.getChildFile ("audio.wav"), audio);
            const tracktion::TimeRange range { {}, tracktion::TimePosition::fromSeconds (audio.getNumSamples() / rate) };
            clip = track->insertWaveClip ("Audio", file, { range, {} }, false).get();
            REQUIRE (clip != nullptr);
            playAsRecorded (*clip, range);
        }

        juce::AudioBuffer<float> render()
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
            return readAudio (written);
        }
    };
}

TEST_CASE ("warp: a marker pulls a click track's clicks to where it says, before and after it")
{
    Song s (clicks (4.0, 0.5));
    auto& warp = warpOn (*s.clip);
    CHECK (warp.getMarkers().size() == 2); // the file's start and end, where they were
    CHECK (clicksAt (onsets (s.render()), { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 }) == "same");

    // The file's 1.0 s at 1.5 s: before it plays at 2/3 speed, after it at 1.2. Adding the
    // marker is enough (Tracktion only noticed a marker moving: patch 0007).
    warp.insertMarker ({ at (1.0), at (1.5) });
    CHECK (clicksAt (onsets (s.render()), warped ({ { 0, 0 }, { 1, 1.5 }, { 4, 4 } }, 0.5, 4.0)) == "same");

    // Moved to 0.5 s: double speed, then 6/7.
    warp.moveMarker (1, at (0.5));
    CHECK (clicksAt (onsets (s.render()), warped ({ { 0, 0 }, { 1, 0.5 }, { 4, 4 } }, 0.5, 4.0)) == "same");

    // Removed: as recorded again.
    warp.removeMarker (1);
    CHECK (clicksAt (onsets (s.render()), { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 }) == "same");
}

TEST_CASE ("warp: several markers, each stretch of the file between two lands between them")
{
    Song s (clicks (8.0, 0.25));
    auto& warp = warpOn (*s.clip);
    // A loose loop pulled straight: hits early, late, early.
    warp.insertMarker ({ at (2.0), at (2.2) });
    warp.insertMarker ({ at (4.0), at (3.7) });
    warp.insertMarker ({ at (6.0), at (6.4) });
    const auto expected = warped ({ { 0, 0 }, { 2, 2.2 }, { 4, 3.7 }, { 6, 6.4 }, { 8, 8 } }, 0.25, 8.0);
    const auto found = onsets (s.render());
    double worst = 0.0;
    for (size_t i = 0; i < std::min (found.size(), expected.size()); ++i)
        worst = std::max (worst, std::abs (found[i] - expected[i]));
    MESSAGE ("worst click off its place: " << worst * 1000.0 << " ms");
    CHECK (found.size() == expected.size());
    CHECK (worst < 0.003);
}

TEST_CASE ("warp: a clip whose start is trimmed starts in the middle of a warped stretch, in place")
{
    // Playback then starts with a jump into the file (patch 0007 primes the stretcher there).
    Song s (clicks (4.0, 0.5));
    auto& warp = warpOn (*s.clip);
    warp.insertMarker ({ at (1.0), at (1.5) });
    s.clip->setStart (at (0.6), true, false); // the first 0.6 s trimmed away, the rest in place
    // Each warped click, from the clip's new start (0.6 s into the warped clip, at 0.6 s).
    std::vector<double> expected;
    for (auto t : warped ({ { 0, 0 }, { 1, 1.5 }, { 4, 4 } }, 0.5, 4.0))
        if (t >= 0.6 - 1.0e-9)
            expected.push_back (t);
    CHECK (clicksAt (onsets (s.render()), expected) == "same");
}

TEST_CASE ("warp: a tone keeps its pitch through a warped stretch")
{
    Song s (tone (4.0, 440.0));
    auto& warp = warpOn (*s.clip);
    warp.insertMarker ({ at (2.0), at (3.0) }); // 2/3 speed, then double speed
    const auto audio = s.render();
    for (auto [from, to] : { std::pair { 0.5, 2.5 }, std::pair { 3.1, 3.9 } })
    {
        const auto hz = frequency (audio, from, to);
        MESSAGE (from << "-" << to << " s: " << hz << " Hz");
        CHECK (std::abs (1200.0 * std::log2 (hz / 440.0)) < 10.0); // Signalsmith: a few cents sharp
    }
}
