// The browser panel's engine side: what a folder lists (daw/Browser) and playing a file before it
// is in the song (daw/FilePreview).
#include "TestHelpers.h"
#include "daw/Browser.h"
#include "daw/FilePreview.h"
#include "daw/Recording.h"

using namespace label;
using namespace label::test;

namespace
{
    bool isWav (const juce::File& f) { return f.hasFileExtension ("wav"); }

    juce::StringArray namesOf (const std::vector<browser::Item>& items)
    {
        juce::StringArray names;
        for (const auto& i : items)
            names.add (i.name);
        return names;
    }

    /** A steady tone as a WAV: `channels` alike, or only the left one sounding. */
    juce::File writeTone (const juce::File& file, double seconds, double rate, int channels, double hz = 440.0)
    {
        juce::AudioBuffer<float> b (channels, (int) (seconds * rate));
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (ch, i, (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate)));

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    }

    std::shared_ptr<FilePreview::Sound> readTone (const juce::File& file, double rate)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        REQUIRE (reader != nullptr);

        auto sound = std::make_shared<FilePreview::Sound>();
        REQUIRE (FilePreview::prepare (*sound, *reader, rate));
        FilePreview::read (*sound, *reader, {}, {});
        return sound;
    }

    /** Upward zero crossings a second: a tone's pitch. */
    double pitchOf (const juce::AudioBuffer<float>& b, double rate)
    {
        const auto* s = b.getReadPointer (0);
        int crossings = 0;
        for (int i = 1; i < b.getNumSamples(); ++i)
            crossings += s[i - 1] < 0.0f && s[i] >= 0.0f;
        return crossings * rate / b.getNumSamples();
    }
}

TEST_CASE ("Browser: a folder lists its folders and the files Label can use, in natural order")
{
    TempFolder temp;
    const auto root = temp.dir;

    for (const auto* name : { "Kick 10.wav", "Kick 2.wav", "melody.mid", "song.ustx", "notes.txt", ".hidden.wav" })
        root.getChildFile (name).replaceWithText ("x");
    root.getChildFile ("Loops").createDirectory();
    root.getChildFile ("Drums").createDirectory();
    root.getChildFile (juce::String ("My Song.") + LABEL_PROJECT_EXTENSION).createDirectory();

    const auto listing = browser::list (root, isWav);
    CHECK (listing.found);
    CHECK_FALSE (listing.truncated);
    CHECK (namesOf (listing.folders) == juce::StringArray { "Drums", "Loops" });
    CHECK (namesOf (listing.files) == juce::StringArray { "Kick 2.wav", "Kick 10.wav", "melody.mid", "My Song", "song.ustx" });

    CHECK (juce::String (browser::nameOf (listing.files[0].kind)) == "audio");
    CHECK (juce::String (browser::nameOf (listing.files[2].kind)) == "score");
    CHECK (juce::String (browser::nameOf (listing.files[3].kind)) == "song");
    CHECK (listing.files[0].bytes == 1);
    CHECK (juce::File (listing.files[3].path).isDirectory());
}

TEST_CASE ("Browser: names outside ASCII list as they are; a folder that isn't there says so")
{
    TempFolder temp;
    const auto name = juce::String::fromUTF8 ("\xe3\x81\x86\xe3\x81\x9f.wav"); // uta.wav in hiragana
    temp.dir.getChildFile (name).replaceWithText ("x");
    CHECK (namesOf (browser::list (temp.dir, isWav).files) == juce::StringArray { name });

    CHECK_FALSE (browser::list (temp.dir.getChildFile ("gone"), isWav).found);
    CHECK (browser::list (temp.dir, isWav, [] { return true; }).files.empty()); // told to stop
}

TEST_CASE ("Browser: added folders follow the user's own, each once, and stay when they're missing")
{
    TempFolder temp;
    const auto here = temp.dir.getFullPathName();
    const auto gone = temp.dir.getChildFile ("unplugged").getFullPathName();
    const auto before = browser::places ({});
    for (const auto& p : before)
        CHECK_FALSE (p.added);

    const auto places = browser::places ({ here, gone, here, "", "not a path" });
    REQUIRE (places.size() == before.size() + 2);
    CHECK (places[before.size()].path == here);
    CHECK (places[before.size()].added);
    CHECK (places[before.size() + 1].name == "unplugged");
}

TEST_CASE ("Browser: how long a file is; 0 when it isn't audio, isn't there or was cut off")
{
    TempFolder temp;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto lengthOf = [&] (const juce::File& f) { return browser::lengthOf (f, formats); };

    const auto tone = writeTone (temp.dir.getChildFile (juce::String::fromUTF8 ("\xe3\x81\x86\xe3\x81\x9f.wav")), 1.5, 44100.0, 2);
    CHECK (lengthOf (tone) == doctest::Approx (1.5));

    const auto text = temp.dir.getChildFile ("notes.wav");
    text.replaceWithText ("not a WAV file");
    CHECK (lengthOf (text) == 0.0);
    CHECK (lengthOf (temp.dir.getChildFile ("gone.wav")) == 0.0);
    CHECK (lengthOf (temp.dir) == 0.0);

    // As a crash leaves a take (the preview's test below has the details).
    juce::MemoryBlock bytes;
    REQUIRE (tone.loadFileAsData (bytes));
    auto* data = static_cast<char*> (bytes.getData());
    int at = 12;
    while (std::memcmp (data + at, "data", 4) != 0)
        at += 8 + (int) juce::ByteOrder::littleEndianInt (data + at + 4);
    std::memset (data + at + 4, 0, 4);
    const auto cut = temp.dir.getChildFile ("cut.wav");
    REQUIRE (cut.replaceWithData (bytes.getData(), bytes.getSize()));
    CHECK (lengthOf (cut) == 0.0);
}

TEST_CASE ("Preview: a file is read at the device's rate, a mono one onto both sides")
{
    TempFolder temp;
    const auto sound = readTone (writeTone (temp.dir.getChildFile ("mono.wav"), 0.5, 44100.0, 1), 96000.0);

    CHECK (sound->complete.load());
    CHECK (sound->ready.load() == 48000);
    CHECK (sound->fileSeconds == doctest::Approx (0.5));
    CHECK (pitchOf (sound->samples, 96000.0) == doctest::Approx (440.0).epsilon (0.01));
    CHECK (sound->samples.getMagnitude (0, 0, 48000) == doctest::Approx (0.5).epsilon (0.03));
    CHECK (sound->samples.getMagnitude (1, 0, 48000) == doctest::Approx (sound->samples.getMagnitude (0, 0, 48000)));
}

TEST_CASE ("Preview: a take a crash cut off is known by its header, without reading it as audio")
{
    TempFolder temp;
    const auto whole = writeTone (temp.dir.getChildFile ("whole.wav"), 0.1, 48000.0, 2);
    CHECK_FALSE (recording::isCutOff (whole));

    // As a crash leaves it: the audio is there, the header still says there is none.
    juce::MemoryBlock bytes;
    REQUIRE (whole.loadFileAsData (bytes));
    auto* data = static_cast<char*> (bytes.getData());
    int at = 12;
    while (std::memcmp (data + at, "data", 4) != 0)
        at += 8 + (int) juce::ByteOrder::littleEndianInt (data + at + 4);
    std::memset (data + at + 4, 0, 4);
    const auto cut = temp.dir.getChildFile ("cut.wav");
    REQUIRE (cut.replaceWithData (bytes.getData(), bytes.getSize()));
    CHECK (recording::isCutOff (cut));

    juce::int64 frames = 0;
    REQUIRE (recording::repairWav (cut, frames).wasOk());
    CHECK_FALSE (recording::isCutOff (cut));

    const auto text = temp.dir.getChildFile ("notes.wav");
    text.replaceWithText ("not a WAV file");
    CHECK_FALSE (recording::isCutOff (text));
}

TEST_CASE ("Preview: a long file is cut after a minute, faded out where it is cut")
{
    TempFolder temp;
    const auto sound = readTone (writeTone (temp.dir.getChildFile ("long.wav"), 61.0, 8000.0, 2), 8000.0);

    CHECK (sound->fileSeconds == doctest::Approx (61.0));
    CHECK (sound->ready.load() == 480000);
    CHECK (std::abs (sound->samples.getSample (0, 479999)) < 0.02f);
    CHECK (sound->samples.getMagnitude (0, 470000, 8000) > 0.4f);
}

TEST_CASE ("Preview: plays to its end, fades out when stopped, and waits for a slow disk")
{
    TempFolder temp;
    constexpr double rate = 48000.0;
    const auto sound = readTone (writeTone (temp.dir.getChildFile ("tone.wav"), 0.1, rate, 2), rate);
    REQUIRE (sound->ready.load() == 4800);

    juce::AudioBuffer<float> out (2, 512);
    const auto block = [&] (FilePreview::Voice& voice, bool stopping) { out.clear(); return voice.render (out.getArrayOfWritePointers(), 2, 512, stopping); };

    SUBCASE ("to its end")
    {
        FilePreview::Voice voice { sound };
        int blocks = 1;
        while (block (voice, false) && blocks < 100)
            ++blocks;
        CHECK (blocks == 10); // 4800 frames in blocks of 512
        CHECK (voice.position == 4800);
    }

    SUBCASE ("stopped: silent within 5 ms, and over")
    {
        FilePreview::Voice voice { sound };
        CHECK (block (voice, false));
        CHECK (out.getMagnitude (0, 0, 512) > 0.3f);
        CHECK_FALSE (block (voice, true));
        CHECK (out.getMagnitude (0, 0, 60) > 0.05f);      // fading, not cut
        CHECK (out.getMagnitude (0, 240, 512 - 240) == 0.0f);
    }

    SUBCASE ("only what has been read is played, and it goes on when there is more")
    {
        sound->complete = false;
        sound->ready = 700;
        FilePreview::Voice voice { sound };
        CHECK (block (voice, false));
        CHECK (block (voice, false)); // 188 frames, then nothing: not over
        CHECK (voice.position == 700);
        CHECK (out.getMagnitude (0, 188, 512 - 188) == 0.0f);
        sound->ready = 4800;
        CHECK (block (voice, false));
        CHECK (voice.position == 1212);
        CHECK_FALSE (FilePreview::Voice().render (out.getArrayOfWritePointers(), 2, 512, false)); // nothing to play
    }
}
