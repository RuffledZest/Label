// Warp markers (time and pitch, step 5: docs/plan-time.md): a moment of a clip's file pinned to a
// point on the clip, the audio between markers stretched to meet them. First, what Tracktion's
// own warp time does: where a click track's clicks land once warped.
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

TEST_CASE ("warp probe: where Tracktion's warp time puts a click track's clicks")
{
    Song s (clicks (4.0, 0.5));
    // Tracktion passes warp markers only to clips that follow the song's tempo (its beat-based
    // real-time path), and the proxy path ignores them.
    REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
    s.clip->setUsesProxy (false);
    s.clip->setWarpTime (true);
    auto& warp = s.clip->getWarpTimeManager();

    juce::StringArray markers;
    for (auto* m : warp.getMarkers())
        markers.add (juce::String (m->sourceTime.inSeconds(), 3) + "->" + juce::String (m->warpTime.inSeconds(), 3));
    MESSAGE ("markers at the start: " << markers.joinIntoString (", ").toStdString());

    MESSAGE ("no marker moved: " << text (onsets (s.render())).toStdString());

    // The file's 1.0 s pinned to 1.5 s on the clip: 0-1 s plays at 2/3 speed, 1-4 s at 1.2.
    warp.insertMarker ({ tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (1.5) });
    MESSAGE ("expected: 0.0000 0.7500 1.5000 1.9167 2.3333 2.7500 3.1667 3.5833");
    MESSAGE ("1.0 -> 1.5: " << text (onsets (s.render())).toStdString());

    // The file's 1.0 s pinned to 0.5 s: 0-1 s at double speed, 1-4 s at 6/7 speed.
    warp.removeAllMarkers();
    warp.insertMarker ({ tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (0.5) });
    MESSAGE ("expected: 0.0000 0.2500 0.5000 1.0833 1.6667 2.2500 2.8333 3.4167");
    MESSAGE ("1.0 -> 0.5: " << text (onsets (s.render())).toStdString());
}

TEST_CASE ("warp probe (rendered copy): where Tracktion's warp time puts a click track's clicks")
{
    Song s (clicks (4.0, 0.5));
    // Tracktion passes warp markers only to clips that follow the song's tempo (its beat-based
    // real-time path), and the proxy path ignores them.
    REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
    MESSAGE ("following, warp time off: " << text (onsets (s.render())).toStdString());
    s.clip->setWarpTime (true);
    auto& warp = s.clip->getWarpTimeManager();

    juce::StringArray markers;
    for (auto* m : warp.getMarkers())
        markers.add (juce::String (m->sourceTime.inSeconds(), 3) + "->" + juce::String (m->warpTime.inSeconds(), 3));
    MESSAGE ("markers at the start: " << markers.joinIntoString (", ").toStdString());

    MESSAGE ("no marker moved: " << text (onsets (s.render())).toStdString());

    // The file's 1.0 s pinned to 1.5 s on the clip: 0-1 s plays at 2/3 speed, 1-4 s at 1.2.
    warp.moveMarker (warp.insertMarker ({ tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (1.0) }), tracktion::TimePosition::fromSeconds (1.5));
    MESSAGE ("expected: 0.0000 0.7500 1.5000 1.9167 2.3333 2.7500 3.1667 3.5833");
    MESSAGE ("1.0 -> 1.5: " << text (onsets (s.render())).toStdString());

    // The file's 1.0 s pinned to 0.5 s: 0-1 s at double speed, 1-4 s at 6/7 speed.
    warp.removeAllMarkers();
    warp.moveMarker (warp.insertMarker ({ tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (1.0) }), tracktion::TimePosition::fromSeconds (0.5));
    MESSAGE ("expected: 0.0000 0.2500 0.5000 1.0833 1.6667 2.2500 2.8333 3.4167");
    MESSAGE ("1.0 -> 0.5: " << text (onsets (s.render())).toStdString());
}
