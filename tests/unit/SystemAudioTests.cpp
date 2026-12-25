// Phone recordings and videos' sound (daw/SystemAudio). tests/fixtures/audio was made with ffmpeg:
// half a second of silence, a second at 440 Hz, then 1.5 s at 880 Hz; phone.m4a is mono, video.mp4 has
// the same sound in stereo.
#include "TestHelpers.h"
#include "daw/DrumFiles.h"
#include "daw/Project.h"
#include "daw/SystemAudio.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::File fixture (const juce::String& name)
    {
        const auto file = juce::File (juce::String::fromUTF8 (LABEL_AUDIO_FIXTURES)).getChildFile (name);
        REQUIRE (file.existsAsFile());
        return file;
    }

    juce::AudioFormatManager& formats()    { return engine().getAudioFileFormatManager().readFormatManager; }

    /** Linux has no such decoder, and Windows "N" editions leave it out. */
    bool canOpen()
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (formats().createReaderFor (fixture ("phone.m4a")));
        if (reader == nullptr)
            MESSAGE ("this system can't decode M4A");
       #if JUCE_MAC
        CHECK (reader != nullptr);
       #endif
        return reader != nullptr;
    }

    juce::AudioBuffer<float> read (juce::AudioFormatReader& reader, juce::int64 start, int count)
    {
        juce::AudioBuffer<float> audio ((int) reader.numChannels, count);
        REQUIRE (reader.read (&audio, 0, count, start, true, true));
        return audio;
    }

    /** Hz, from its crossings upwards between two times. */
    double pitchOf (const juce::AudioBuffer<float>& audio, double rate, double from, double to)
    {
        int crossings = 0;
        for (int i = (int) (from * rate); i < (int) (to * rate); ++i)
            if (audio.getSample (0, i) < 0 && audio.getSample (0, i + 1) >= 0)
                ++crossings;
        return crossings / (to - from);
    }

    void checkSound (juce::AudioFormatReader& reader)
    {
        CHECK (reader.sampleRate == 44100.0);
        CHECK (std::abs (reader.lengthInSamples / 44100.0 - 3.0) < 0.1);
        const auto all = read (reader, 0, (int) reader.lengthInSamples);
        // Within the encoder's and decoder's delay (up to 0.05 s).
        CHECK (all.getMagnitude (0, 0, 18000) < 0.05f);
        CHECK (all.getMagnitude (0, 26500, 30000) > 0.3f);
        CHECK (std::abs (pitchOf (all, 44100.0, 0.7, 1.4) - 440.0) < 4.0);
        CHECK (std::abs (pitchOf (all, 44100.0, 1.7, 2.8) - 880.0) < 4.0);
    }
}

TEST_CASE ("phone audio: an M4A and a video's sound can be read")
{
    if (! canOpen())
        return;

    for (const auto* name : { "phone.m4a", "video.mp4" })
    {
        CAPTURE (juce::String (name));
        const std::unique_ptr<juce::AudioFormatReader> reader (formats().createReaderFor (fixture (name)));
        REQUIRE (reader != nullptr);
        CHECK (reader->numChannels == (juce::String (name) == "phone.m4a" ? 1u : 2u));
        checkSound (*reader);
    }
}

TEST_CASE ("phone audio: reading back and forth gives the same sound as reading through")
{
    if (! canOpen())
        return;

    const auto file = fixture ("phone.m4a");
    const std::unique_ptr<juce::AudioFormatReader> through (formats().createReaderFor (file)), jumping (formats().createReaderFor (file));
    REQUIRE (through != nullptr);
    REQUIRE (jumping != nullptr);
    const auto length = (int) through->lengthInSamples;
    const auto all = read (*through, 0, length);

    for (const auto start : { 100000, 30000, 30500, 0, 66000, 65000, 110000, 1 })
    {
        CAPTURE (start);
        const auto part = read (*jumping, start, 5000);
        float worst = 0;
        for (int i = 0; i < 5000; ++i)
            worst = juce::jmax (worst, std::abs (part.getSample (0, i) - all.getSample (0, start + i)));
        CHECK (worst < 0.01f);
    }

    // Past the end is silence, not an error.
    CHECK (read (*jumping, length + 1000, 500).getMagnitude (0, 500) == 0.0f);
}

TEST_CASE ("phone audio: a song and a pad keep a WAV of it")
{
    CHECK (systemaudio::isKeptAsWav (juce::File::getCurrentWorkingDirectory().getChildFile ("Voice 001.M4A")));
    CHECK_FALSE (systemaudio::isKeptAsWav (juce::File::getCurrentWorkingDirectory().getChildFile ("loop.mp3")));

    TempFolder temp;
    const auto project = Project::createUntitled (engine());
    juce::StringArray errors;

    // One that can't be opened says what to do, and leaves nothing behind.
    const auto broken = temp.dir.getChildFile ("Broken.m4a");
    REQUIRE (broken.replaceWithText ("not audio"));
    CHECK (project->importAudio ({ broken }, nullptr, {}, errors).isEmpty());
    REQUIRE (errors.size() == 1);
    CHECK (errors[0] == "Broken.m4a couldn't be opened. Convert it to WAV or MP3 and try again.");
    CHECK (project->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 0);

    if (! canOpen())
        return;

    errors.clear();
    const auto clips = project->importAudio ({ fixture ("phone.m4a") }, nullptr, {}, errors);
    REQUIRE (clips.size() == 1);
    CHECK (errors.isEmpty());
    const auto source = clips[0]->getSourceFileReference().getFile();
    CHECK (source == project->getAudioFolder().getChildFile ("phone.wav"));
    CHECK (std::abs (clips[0]->getPosition().getLength().inSeconds() - 3.0) < 0.1);
    const std::unique_ptr<juce::AudioFormatReader> wav (juce::WavAudioFormat().createReaderFor (source.createInputStream().release(), true));
    REQUIRE (wav != nullptr);
    checkSound (*wav);

    const auto forPad = drumfiles::readable (fixture ("video.mp4"), project->getBundle(), formats());
    CHECK (forPad == project->getAudioFolder().getChildFile ("video.wav"));
    CHECK (drumfiles::bringIn (forPad, project->getBundle()) == "audio/video.wav");
}
