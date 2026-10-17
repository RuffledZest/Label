// UTAU voicebanks, Japanese lyrics, the phonemizer and the WORLD renderer.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "vocal/utau/Kana.h"
#include "vocal/utau/Phonemizer.h"
#include "vocal/utau/Synthesizer.h"
#include "vocal/utau/TextEncoding.h"
#include "vocal/utau/Voicebank.h"
#include <world/harvest.h>
#include <thread>

namespace label::test
{

using namespace label::vocal;

namespace
{
    juce::String u8 (const char* text)    { return juce::String::fromUTF8 (text); }

    VocalNote note (double start, double end, int pitch, const char* lyric)
    {
        return { start, end, pitch, u8 (lyric), 1.0f };
    }

    /** The test voicebank, generated once per test run. */
    const juce::File& testVoiceFolder()
    {
        static TempFolder folder;
        static const auto bank = makeTestVoicebank (folder.dir.getChildFile ("Label Test Voice"));
        return bank;
    }

    std::shared_ptr<const Voicebank> testVoice()
    {
        juce::String error;
        auto bank = Voicebank::load (testVoiceFolder(), error);
        REQUIRE_MESSAGE (bank != nullptr, error);
        return bank;
    }

    /** Median pitch (Hz) of rendered audio between two times (seconds into the buffer). */
    double measuredPitch (const RenderedPhrase& r, double from, double to)
    {
        const auto first = (int) ((from - r.start) * voiceSampleRate);
        const auto count = (int) ((to - from) * voiceSampleRate);
        REQUIRE (first >= 0);
        REQUIRE (first + count <= r.audio.getNumSamples());

        std::vector<double> x ((size_t) count);
        for (int i = 0; i < count; ++i)
            x[(size_t) i] = r.audio.getSample (0, first + i);

        HarvestOption option;
        InitializeHarvestOption (&option);
        option.frame_period = 5.0;
        const auto frames = GetSamplesForHarvest ((int) voiceSampleRate, count, 5.0);
        std::vector<double> times ((size_t) frames), f0 ((size_t) frames);
        Harvest (x.data(), count, (int) voiceSampleRate, &option, times.data(), f0.data());

        std::vector<double> voiced;
        for (auto hz : f0)
            if (hz > 0)
                voiced.push_back (hz);

        if (voiced.empty())
            return 0;

        std::sort (voiced.begin(), voiced.end());
        return voiced[voiced.size() / 2];
    }

    double rms (const RenderedPhrase& r, double from, double to)
    {
        const auto first = juce::jlimit (0, r.audio.getNumSamples(), (int) ((from - r.start) * voiceSampleRate));
        const auto last = juce::jlimit (first, r.audio.getNumSamples(), (int) ((to - r.start) * voiceSampleRate));
        return last > first ? r.audio.getRMSLevel (0, first, last - first) : 0.0;
    }

    double cents (double hz, int midiNote)     { return 1200.0 * std::log2 (hz / (440.0 * std::pow (2.0, (midiNote - 69) / 12.0))); }
}

TEST_CASE ("voicebank text: UTF-8 with or without a BOM, otherwise Shift-JIS")
{
    const unsigned char shiftJis[] = { 0x82, 0xA0, 0x82, 0xA9 }; // あか
    CHECK (decodeVoicebankText (shiftJis, sizeof (shiftJis)) == u8 ("あか"));

    const unsigned char utf8Bom[] = { 0xEF, 0xBB, 0xBF, 0xE3, 0x81, 0x8B }; // BOM + か
    CHECK (decodeVoicebankText (utf8Bom, sizeof (utf8Bom)) == u8 ("か"));

    const auto plain = u8 ("さ.wav=さ,1,2,3,4,5");
    CHECK (decodeVoicebankText (plain.toRawUTF8(), plain.getNumBytesAsUTF8()) == plain);
}

TEST_CASE ("oto.ini lines: fields, a blank alias, and both kinds of cutoff")
{
    const auto folder = juce::File::getCurrentWorkingDirectory();
    const auto entries = parseOto (u8 ("_あ.wav=- あ,100,60,-400,50,10\n"
                                       "か.wav=,20.5,80,150,70,25\n"
                                       "not an entry\n"
                                       "sub\\さ.wav=さ,1,2,3,4,5\n"), folder);
    REQUIRE (entries.size() == 3);

    CHECK (entries[0].alias == u8 ("- あ"));
    CHECK (entries[0].file == folder.getChildFile (u8 ("_あ.wav")));
    CHECK (entries[0].offset == 100);
    CHECK (entries[0].preutterance == 50);
    CHECK (entries[0].lengthMs (1000) == doctest::Approx (400)); // negative cutoff: from the offset

    CHECK (entries[1].alias == u8 ("か")); // blank alias: the file name
    CHECK (entries[1].offset == doctest::Approx (20.5));
    CHECK (entries[1].lengthMs (1000) == doctest::Approx (1000 - 150 - 20.5)); // positive: from the end

    CHECK (entries[2].file == folder.getChildFile ("sub").getChildFile (u8 ("さ.wav")));
}

TEST_CASE ("note names in prefix.map")
{
    CHECK (Voicebank::noteNumberFromName ("C4") == 60);
    CHECK (Voicebank::noteNumberFromName ("A4") == 69);
    CHECK (Voicebank::noteNumberFromName ("C#4") == 61);
    CHECK (Voicebank::noteNumberFromName ("Bb3") == 58);
    CHECK (Voicebank::noteNumberFromName ("B7") == 107);
    CHECK (Voicebank::noteNumberFromName ("X4") == -1);
    CHECK (Voicebank::noteNumberFromName ("") == -1);
}

TEST_CASE ("lyrics: romaji and katakana become hiragana")
{
    CHECK (kana::toHiragana ("ka") == u8 ("か"));
    CHECK (kana::toHiragana ("kya") == u8 ("きゃ"));
    CHECK (kana::toHiragana ("shi") == u8 ("し"));
    CHECK (kana::toHiragana ("tsu") == u8 ("つ"));
    CHECK (kana::toHiragana ("konnichiwa") == u8 ("こんにちわ"));
    CHECK (kana::toHiragana ("kitte") == u8 ("きって"));
    CHECK (kana::toHiragana ("kan") == u8 ("かん"));
    CHECK (kana::toHiragana ("Teto") == u8 ("てと"));
    CHECK (kana::toHiragana (u8 ("カタカナ")) == u8 ("かたかな"));
    CHECK (kana::toHiragana (u8 ("さ")) == u8 ("さ"));
    CHECK (kana::toHiragana (u8 ("a か")) == u8 ("a か")); // an alias typed as is stays as is

    CHECK (kana::endingVowel (u8 ("か")) == "a");
    CHECK (kana::endingVowel (u8 ("きゃ")) == "a");
    CHECK (kana::endingVowel (u8 ("ん")) == "n");
    CHECK (kana::endingVowel (u8 ("かっ")) == "a");
    CHECK (kana::endingVowel ("ko") == "o");
    CHECK (kana::endingVowel ("+") == "");
}

TEST_CASE ("a typed lyric line splits into one syllable per note")
{
    CHECK (kana::splitLyrics (u8 ("さくら さくら")) == juce::StringArray { u8 ("さ"), u8 ("く"), u8 ("ら"), u8 ("さ"), u8 ("く"), u8 ("ら") });
    CHECK (kana::splitLyrics (u8 ("きゃりー")) == juce::StringArray { u8 ("きゃ"), u8 ("り"), "+" });
    CHECK (kana::splitLyrics ("sakura") == juce::StringArray { u8 ("さ"), u8 ("く"), u8 ("ら") });
    CHECK (kana::splitLyrics ("ka-ra R ke") == juce::StringArray { u8 ("か"), u8 ("ら"), "R", u8 ("け") });
    CHECK (kana::splitLyrics (u8 ("カラオケ")) == juce::StringArray { u8 ("か"), u8 ("ら"), u8 ("お"), u8 ("け") });
    CHECK (kana::splitLyrics ("") == juce::StringArray());
}

TEST_CASE ("notes split into phrases at rests and gaps; overlaps are trimmed")
{
    const auto phrases = splitPhrases ({
        note (1.0, 1.5, 60, "ka"),
        note (0.0, 0.6, 60, "a"),   // overlaps the next note: trimmed to end at 0.5
        note (0.5, 1.0, 62, "i"),
        note (2.0, 2.5, 64, "R"),   // a rest: dropped, and ends the phrase
        note (2.5, 3.0, 64, "u"),
        note (3.5, 4.0, 64, "e"),   // after a gap: a new phrase
    });

    REQUIRE (phrases.size() == 3);
    CHECK (phrases[0].size() == 3);
    CHECK (phrases[0][0].end == doctest::Approx (0.5));
    CHECK (phrases[1].size() == 1);
    CHECK (phrases[2].front().lyric == "e");
}

TEST_CASE ("phonemizer: CV, VCV, prefix.map, extensions and missing sounds")
{
    const auto folder = juce::File::getCurrentWorkingDirectory();

    SUBCASE ("a CV bank uses the plain kana")
    {
        auto bank = Voicebank::fromOto (u8 ("か.wav=か,0,0,0,0,0\nき.wav=き,0,0,0,0,0\nあ.wav=あ,0,0,0,0,0\n"), folder);
        juce::StringArray missing;
        const auto units = phonemize (*bank, { note (0, 1, 60, "ka"), note (1, 2, 60, "き"), note (2, 3, 60, "+") }, missing);

        REQUIRE (units.size() == 2);
        CHECK (units[0].alias == u8 ("か"));
        CHECK (units[1].alias == u8 ("き"));
        CHECK (units[1].lastNote == 2); // "+" extends the previous sound
        CHECK (missing.isEmpty());
    }

    SUBCASE ("a VCV bank joins each sound to the previous vowel")
    {
        auto bank = Voicebank::fromOto (u8 ("1.wav=- か,0,0,0,0,0\n2.wav=a き,0,0,0,0,0\n3.wav=き,0,0,0,0,0\n4.wav=i か,0,0,0,0,0\n"), folder);
        juce::StringArray missing;
        const auto units = phonemize (*bank, { note (0, 1, 60, "か"), note (1, 2, 60, "き"), note (2, 3, 60, "ka") }, missing);

        REQUIRE (units.size() == 3);
        CHECK (units[0].alias == u8 ("- か"));
        CHECK (units[1].alias == u8 ("a き"));
        CHECK (units[2].alias == u8 ("i か"));
    }

    SUBCASE ("prefix.map picks the sound recorded for the note's pitch")
    {
        auto bank = Voicebank::fromOto (u8 ("1.wav=か,0,0,0,0,0\n2.wav=か_H,0,0,0,0,0\n"), folder, "C5\t\t_H\nB4\t\t_H\n");
        juce::StringArray missing;
        const auto units = phonemize (*bank, { note (0, 1, 60, "か"), note (1, 2, 72, "か") }, missing);

        CHECK (units[0].alias == u8 ("か"));
        CHECK (units[1].alias == u8 ("か_H"));
    }

    SUBCASE ("a lyric the bank lacks is sung on its vowel and reported")
    {
        auto bank = Voicebank::fromOto (u8 ("1.wav=あ,0,0,0,0,0\n"), folder);
        juce::StringArray missing;
        const auto units = phonemize (*bank, { note (0, 1, 60, "ぱ") }, missing);

        CHECK (units[0].alias == u8 ("あ"));
        CHECK (missing == juce::StringArray { u8 ("ぱ") });
    }
}

TEST_CASE ("loading a voicebank folder (Shift-JIS oto.ini, hiragana file names)")
{
    const auto bank = testVoice();
    CHECK (bank->getName() == "Label Test Voice");
    CHECK (bank->size() == 34);

    const auto* ka = bank->find (u8 ("か"));
    REQUIRE (ka != nullptr);
    CHECK (ka->file.existsAsFile());
    CHECK (ka->preutterance == doctest::Approx (65));

    SUBCASE ("choosing the folder it was unzipped into finds the bank inside")
    {
        juce::String error;
        auto parent = Voicebank::load (testVoiceFolder().getParentDirectory(), error);
        REQUIRE (parent != nullptr);
        CHECK (parent->getName() == "Label Test Voice");
    }

    SUBCASE ("a folder without oto.ini is refused with a reason")
    {
        TempFolder empty;
        juce::String error;
        CHECK (Voicebank::load (empty.dir, error) == nullptr);
        CHECK (error.contains ("oto.ini"));
    }
}

TEST_CASE ("analysis finds the recorded pitch, and is shared between users")
{
    const auto bank = testVoice();
    AnalysisCache cache;
    const auto* a = bank->find (u8 ("あ"));
    REQUIRE (a != nullptr);

    std::shared_ptr<const SoundAnalysis> first, second;
    std::thread other ([&] { second = cache.get (*a); });
    first = cache.get (*a);
    other.join();

    REQUIRE (first != nullptr);
    CHECK (first == second); // analysed once
    CHECK (first->medianF0 == doctest::Approx (220.0).epsilon (0.02));
    CHECK (first->frames == doctest::Approx (first->lengthMs / framePeriodMs).epsilon (0.05));
    CHECK (cache.bytesUsed() == first->bytes());
}

TEST_CASE ("a rendered phrase sings each note at its pitch, on time")
{
    const auto bank = testVoice();
    AnalysisCache cache;
    juce::StringArray missing;

    // あ (C4) then か (E4) then ら (G4), half a second each from 1.0 s.
    const Phrase phrase { note (1.0, 1.5, 60, "a"), note (1.5, 2.0, 64, "ka"), note (2.0, 2.6, 67, "ra") };
    const auto r = renderPhrase (*bank, phrase, cache, missing);

    REQUIRE (r.audio.getNumSamples() > 0);
    CHECK (missing.isEmpty());

    // The first sound starts before its note by its preutterance (20 ms), so the vowel is on the beat.
    CHECK (r.start < 1.0);
    CHECK (r.start > 0.95);

    CHECK (std::abs (cents (measuredPitch (r, 1.15, 1.4), 60)) < 25);
    CHECK (std::abs (cents (measuredPitch (r, 1.65, 1.9), 64)) < 25);
    CHECK (std::abs (cents (measuredPitch (r, 2.15, 2.3), 67)) < 25);

    // Loud while singing, quiet before the phrase and after it ends.
    CHECK (rms (r, 1.1, 1.4) > 0.05);
    CHECK (rms (r, 2.2, 2.5) > 0.05);
    CHECK (rms (r, r.start, 0.99) < 0.01);
    CHECK (rms (r, 2.7, 3.0) < 0.002);

    // The consonant of か is unvoiced noise: just before its note, the voice goes quiet-ish
    // compared with the vowel (it sits inside the preutterance, ~65 ms before 1.5 s).
    CHECK (rms (r, 1.46, 1.48) < rms (r, 1.6, 1.8));
}

TEST_CASE ("rendering can be cancelled")
{
    const auto bank = testVoice();
    AnalysisCache cache;
    juce::StringArray missing;
    std::atomic<bool> cancel { true };
    CHECK (renderPhrase (*bank, { note (0, 1, 60, "a") }, cache, missing, &cancel).audio.getNumSamples() == 0);
}

TEST_CASE ("golden audio: a fixed phrase renders the same as the reference")
{
    // If this fails after an intended change to the renderer, listen to both files, then
    // update the reference with LABEL_UPDATE_GOLDEN=1 and commit it.
    const auto golden = juce::File (LABEL_GOLDEN_DIR).getChildFile ("sakura.wav");
    const auto bank = testVoice();
    AnalysisCache cache;
    juce::StringArray missing;

    const Phrase phrase { note (0.5, 0.9, 69, "さ"), note (0.9, 1.3, 71, "く"), note (1.3, 2.2, 72, "ら"),
                          note (2.2, 2.5, 71, "+") };
    const auto r = renderPhrase (*bank, phrase, cache, missing);
    REQUIRE (r.audio.getNumSamples() > 0);

    if (juce::SystemStats::getEnvironmentVariable ("LABEL_UPDATE_GOLDEN", {}).isNotEmpty() || ! golden.existsAsFile())
    {
        golden.getParentDirectory().createDirectory();
        golden.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (golden.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (voiceSampleRate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (r.audio, 0, r.audio.getNumSamples());
        writer.reset();
        FAIL_CHECK ("Wrote a new golden file (" << golden.getFullPathName() << "): listen to it, then commit it.");
        return;
    }

    const auto reference = readAudio (golden);
    REQUIRE (reference.getNumSamples() == r.audio.getNumSamples());

    // Compare as signal-to-difference ratio: compilers may differ in the last bits.
    double signal = 0, difference = 0;
    for (int i = 0; i < reference.getNumSamples(); ++i)
    {
        const auto s = (double) reference.getSample (0, i);
        const auto d = s - r.audio.getSample (0, i);
        signal += s * s;
        difference += d * d;
    }

    const auto snrDb = 10.0 * std::log10 (signal / std::max (difference, 1e-30));
    INFO ("signal-to-difference: " << snrDb << " dB");
    CHECK (snrDb > 50.0);
}

} // namespace label::test
