#include "TestHelpers.h"
#include "daw/Exporter.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::File exportAndWait (Exporter& exporter, te::Edit& edit, const Exporter::Settings& s, const juce::File& dest)
    {
        bool done = false;
        juce::Result result = juce::Result::ok();
        juce::File written;
        float lastProgress = 0;

        exporter.start (edit, s, dest,
                        [&] (float p) { lastProgress = p; },
                        [&] (juce::Result r, juce::File f) { result = r; written = f; done = true; });

        REQUIRE (exporter.isBusy());
        REQUIRE (waitFor ([&] { return done; }, 30000));
        CHECK_MESSAGE (result.wasOk(), result.getErrorMessage());
        CHECK_FALSE (exporter.isBusy());
        juce::ignoreUnused (lastProgress);
        return written;
    }
}

TEST_CASE ("export settings are checked")
{
    Exporter::Settings s;
    CHECK (Exporter::validate (s).isEmpty());

    s.format = "mp3";
    CHECK (Exporter::validate (s).isNotEmpty());

    s = {};
    s.format = "flac";
    s.bitDepth = 32;
    CHECK (Exporter::validate (s).contains ("FLAC"));

    s = {};
    s.sampleRate = 8000;
    CHECK (Exporter::validate (s).isNotEmpty());
}

TEST_CASE ("exporting writes the song in the chosen format, with a tail")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0, 220.0, 0.5f) },
                                nullptr, tracktion::TimePosition::fromSeconds (0.5), errors).size() == 1);

    Exporter exporter;

    struct Case { const char* format; int bits; double rate; };
    for (const auto& c : { Case { "wav", 24, 48000.0 }, Case { "flac", 16, 44100.0 }, Case { "wav", 32, 96000.0 } })
    {
        CAPTURE (c.format);
        CAPTURE (c.bits);

        Exporter::Settings s;
        s.format = c.format;
        s.bitDepth = c.bits;
        s.sampleRate = c.rate;
        s.tailSeconds = 1.0;

        const auto file = exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile (juce::String ("song-") + juce::String (c.bits) + "." + c.format));
        REQUIRE (file.existsAsFile());

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        REQUIRE (reader != nullptr);

        CHECK (reader->sampleRate == c.rate);
        CHECK ((int) reader->bitsPerSample == c.bits);
        CHECK (reader->usesFloatingPointData == (c.bits == 32));

        // 0.5 s silence + 2 s tone + 1 s tail.
        const auto seconds = (double) reader->lengthInSamples / reader->sampleRate;
        CHECK (seconds == doctest::Approx (3.5).epsilon (0.03));

        const auto audio = readAudio (file);
        CHECK (audio.getMagnitude (0, audio.getNumSamples()) == doctest::Approx (0.5).epsilon (0.05));
    }

    SUBCASE ("re-exporting over an existing file replaces it cleanly (regression)")
    {
        const auto dest = temp.dir.getChildFile ("again.wav");
        Exporter::Settings big;
        big.bitDepth = 32;
        big.sampleRate = 96000;
        exportAndWait (exporter, song->getEdit(), big, dest);

        Exporter::Settings small;
        small.bitDepth = 16;
        small.sampleRate = 44100;
        exportAndWait (exporter, song->getEdit(), small, dest);

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (dest));
        REQUIRE (reader != nullptr);
        CHECK ((int) reader->bitsPerSample == 16);
        CHECK (reader->sampleRate == 44100.0);
        // 2.5 s song + 3 s default tail, 16-bit stereo: ~0.97 MB. Leftover 32-bit/96 kHz data would be ~4.2 MB.
        CHECK (dest.getSize() < 1100000);
    }
}
