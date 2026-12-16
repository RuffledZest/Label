// Audio clips that follow the song's tempo (time and pitch, step 2: docs/plan-time.md).
#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/Exporter.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A mono file of short clicks every `every` seconds, `seconds` long. */
    juce::File writeClicks (const juce::File& file, double seconds, double every)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        b.clear();
        for (double t = 0.0; t < seconds - 1.0e-9; t += every)
            for (int i = 0; i < 48; ++i) // 1 ms
                b.setSample (0, (int) (t * rate) + i, 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / rate));

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    }

    /** Where the clicks in channel 0 start, in seconds (each the first sample above half scale). */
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

    juce::AudioBuffer<float> render (te::Edit& edit, const juce::File& dir)
    {
        const auto out = dir.getChildFile ("out.wav");
        out.deleteFile();
        Exporter exporter;
        Exporter::Settings settings;
        settings.bitDepth = 32;
        settings.sampleRate = rate;
        settings.tailSeconds = 0.0;
        bool done = false;
        juce::File written;
        exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
        REQUIRE (waitFor ([&] { return done; }, 30000));
        return readAudio (written);
    }
}

TEST_CASE ("EXPLORE follow tempo")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 100.0);

    auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
    const auto file = writeClicks (temp.dir.getChildFile ("clicks.wav"), 2.0, 0.5); // 4 beats at 120
    auto clip = track->insertWaveClip ("Clicks", file, { { {}, tracktion::TimePosition::fromSeconds (2.0) }, {} }, false);
    REQUIRE (clip != nullptr);
    playAsRecorded (*clip, { {}, tracktion::TimePosition::fromSeconds (2.0) });

    const auto show = [&] (const char* when)
    {
        const auto p = clip->getPosition();
        MESSAGE (when << ": start " << p.getStart().inSeconds() << " length " << p.getLength().inSeconds() << " offset " << p.getOffset().inSeconds()
                      << " autoTempo " << (int) clip->getAutoTempo() << " mode " << (int) clip->getActualTimeStretchMode()
                      << " proxy " << (int) clip->usesTimeStretchedProxy() << " beats " << clip->getLengthInBeats().inBeats()
                      << " loopBpm " << clip->getLoopInfo().getBpm (clip->getAudioFile().getInfo()));
    };
    show ("plain");
    MESSAGE ("plain onsets: " << juce::String (onsets (render (edit, temp.dir)).size()));

    const auto info = clip->getAudioFile().getInfo();
    clip->getLoopInfo().setBpm (120.0, info);
    clip->setAutoTempo (true);
    show ("after autoTempo");

    const auto ready = waitFor ([&] { return clipedits::reversedCopiesReady (edit)
                                          && clip->getPlaybackFile().getFile().existsAsFile()
                                          && ! edit.engine.getRenderManager().isProxyBeingGenerated (clip->getPlaybackFile()); }, 30000);
    MESSAGE ("proxy ready " << (int) ready << " file " << clip->getPlaybackFile().getFile().getFullPathName());
    show ("ready");

    juce::String text;
    for (auto t : onsets (render (edit, temp.dir)))
        text << juce::String (t, 3) << " ";
    MESSAGE ("following onsets: " << text);

    tempo::setBpm (edit, 0, 150.0);
    show ("tempo 150");
    waitFor ([&] { return clip->getPlaybackFile().getFile().existsAsFile() && ! edit.engine.getRenderManager().isProxyBeingGenerated (clip->getPlaybackFile()); }, 30000);
    juce::String text2;
    for (auto t : onsets (render (edit, temp.dir)))
        text2 << juce::String (t, 3) << " ";
    MESSAGE ("at 150 onsets: " << text2);
}
