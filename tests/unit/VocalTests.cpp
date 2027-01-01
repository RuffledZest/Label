// UTAU voicebanks, Japanese lyrics, the phonemizer and the WORLD renderer.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "vocal/core/SincResampler.h"
#include "vocal/core/VocalRenderer.h"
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

    const juce::File& testVoiceFolder()   { return sharedTestVoicebank(); }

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

TEST_CASE ("voicebank text: UTF-8 with or without a BOM, UTF-16 with one, otherwise Shift-JIS")
{
    const unsigned char shiftJis[] = { 0x82, 0xA0, 0x82, 0xA9 }; // あか
    CHECK (decodeVoicebankText (shiftJis, sizeof (shiftJis)) == u8 ("あか"));

    const unsigned char utf8Bom[] = { 0xEF, 0xBB, 0xBF, 0xE3, 0x81, 0x8B }; // BOM + か
    CHECK (decodeVoicebankText (utf8Bom, sizeof (utf8Bom)) == u8 ("か"));

    // A readme saved as UTF-16 (Notepad's "Unicode"), little- and big-endian.
    const unsigned char utf16le[] = { 0xFF, 0xFE, 0x0C, 0x30, 0x4B, 0x30, 0x41, 0x00 }; // 「かA
    CHECK (decodeVoicebankText (utf16le, sizeof (utf16le)) == u8 ("「かA"));
    const unsigned char utf16be[] = { 0xFE, 0xFF, 0x30, 0x4B, 0x00, 0x41 };             // かA
    CHECK (decodeVoicebankText (utf16be, sizeof (utf16be)) == u8 ("かA"));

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
        CHECK_FALSE (units[0].borrowed);
    }

    SUBCASE ("a VCV bank without fresh starts borrows a sound joined from another vowel")
    {
        // Like Teto's 連続音: no "- さ" and no "さ", only sounds joined from a vowel.
        auto bank = Voicebank::fromOto (u8 ("1.wav=a さ,0,0,0,0,0\n2.wav=o さ,0,0,0,0,0\n3.wav=a い,0,0,0,0,0\n"), folder);
        juce::StringArray missing;
        const auto units = phonemize (*bank, { note (0, 1, 60, "さ"), note (1, 2, 60, "い"), note (2, 3, 60, "さ") }, missing);

        REQUIRE (units.size() == 3);
        CHECK (units[0].alias == u8 ("a さ")); // the phrase's start, from its consonant
        CHECK (units[0].borrowed);
        CHECK (units[1].alias == u8 ("a い")); // joined as usual
        CHECK_FALSE (units[1].borrowed);
        CHECK (units[2].alias == u8 ("a さ")); // no "i さ": borrowed too
        CHECK (units[2].borrowed);
        CHECK (missing.isEmpty());
    }

    SUBCASE ("after a consonant-only note, the borrowed sound is joined from that note's vowel")
    {
        // "blind" with Teto's 連続音: "b" (ぶ, consonant only) then ら. Joined from "a", the "a"
        // crept in ("ba-rind"); joined from ぶ's own "u", the mouth is already there.
        auto bank = Voicebank::fromOto (u8 ("1.wav=a ら,0,0,0,0,0\n2.wav=u ら,0,0,0,0,0\n3.wav=a ぶ,0,0,0,0,0\n"), folder);
        juce::StringArray missing;
        auto b = note (0, 0.1, 60, "ぶ");
        b.consonantOnly = true;
        const auto units = phonemize (*bank, { b, note (0.1, 1, 60, "ら"), note (1, 2, 60, "ら") }, missing);

        REQUIRE (units.size() == 3);
        CHECK (units[1].alias == u8 ("u ら"));
        CHECK (units[1].borrowed);
        CHECK (units[2].alias == u8 ("a ら")); // joined from the sung "a" as usual
        CHECK_FALSE (units[2].borrowed);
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

TEST_CASE ("analysis: where a VCV sound's opening vowel ends, and which frames are noise")
{
    // A made-up "a す"-like recording at 220 Hz: the vowel "a" for 150 ms, an "s" (noise) for
    // 80 ms, then the vowel "u". Its oto calls everything up to 400 ms consonant, so the vowel
    // after the "s" is inside the area where D4C's voiced/unvoiced test runs.
    TempFolder temp;
    const auto file = temp.dir.getChildFile ("as.wav");
    {
        const auto rate = voiceSampleRate;
        juce::AudioBuffer<float> audio (1, (int) (0.6 * rate));
        juce::Random random (7);
        const auto vowel = [] (double hz, std::initializer_list<double> formants)
        {
            double gain = 0;
            for (auto f : formants)
                gain += 1.0 / (1.0 + std::pow ((hz - f) / 90.0, 2.0));
            return gain;
        };

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto t = i / rate;
            double y = 0;

            // The second vowel is bright (strong harmonics up to 7 kHz): periodic, but the kind of
            // frame D4C's test calls unvoiced.
            if (t < 0.15)
                for (int h = 1; h * 220.0 < 5000.0; ++h)
                    y += vowel (h * 220.0, { 800, 1200, 2500 }) * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * h * t) / h;
            else if (t >= 0.23)
                for (int h = 1; h * 220.0 < 10000.0; ++h)
                    y += 0.3 * vowel (h * 220.0, { 350, 4500, 5500, 6500 }) * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * h * t);
            else
                y = 0.3 * (random.nextDouble() * 2.0 - 1.0);

            audio.setSample (0, i, (float) (0.3 * y));
        }

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (file), rate, 1, 16, {}, 0));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    const auto entries = parseOto (u8 ("as.wav=a す,0,400,-600,280,100"), temp.dir);
    REQUIRE (entries.size() == 1);
    const auto s = AnalysisCache::analyse (entries[0]);
    REQUIRE (s != nullptr);

    // The "a" gives way where the "s" starts (150 ms), well after the oto's overlap (100 ms).
    CHECK (s->leadInEndMs > 120);
    CHECK (s->leadInEndMs < 160);

    const auto noise = [&] (double ms)
    {
        const auto frame = (int) (ms / framePeriodMs);
        const auto hzPerBin = voiceSampleRate / s->fftSize;
        double sum = 0;
        int count = 0;
        for (int b = (int) (500 / hzPerBin); b < (int) (4000 / hzPerBin); ++b, ++count)
            sum += s->aperiodicity[(size_t) frame * (size_t) s->bins + (size_t) b];
        return sum / count;
    };

    // Both vowels stay voiced, though they're inside the consonant area; the "s" stays noise.
    for (double ms = 20; ms < 130; ms += 5)
        CHECK_MESSAGE (noise (ms) < 0.3, ms);
    for (double ms = 260; ms < 400; ms += 5)
        CHECK_MESSAGE (noise (ms) < 0.3, ms);
    CHECK (noise (190) > 0.5);
}

TEST_CASE ("many threads can ask for the same voicebank sounds at once")
{
    // Phrase renders and auditions run on several threads and often need the same sound at the
    // same moment. (This once corrupted memory: JUCE's file calls write into a shared path string.)
    const auto bank = testVoice();
    std::vector<const OtoEntry*> sounds;
    for (const char* alias : { "あ", "か", "さ", "た", "な", "ま", "ら" })
        sounds.push_back (bank->find (u8 (alias)));

    AnalysisCache cache;
    std::atomic<int> failures { 0 };
    std::vector<std::thread> threads;

    for (int t = 0; t < 8; ++t)
        threads.emplace_back ([&]
        {
            for (int round = 0; round < 300; ++round)
                for (const auto* sound : sounds)
                    if (cache.get (*sound) == nullptr)
                        ++failures;
        });

    for (auto& thread : threads)
        thread.join();

    CHECK (failures == 0);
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

TEST_CASE ("breaths: one lyric for every bank, whatever it calls its own")
{
    for (const auto* lyric : { "br", "BR", " br ", "AP", "息", "吸", "ブレス" })
        CHECK (kana::isBreath (u8 (lyric)));
    for (const auto* lyric : { "", "bra", "ap", "breath", "ぶ", "R", "+" })
        CHECK_FALSE (kana::isBreath (u8 (lyric)));

    const auto folder = juce::File::getCurrentWorkingDirectory();
    const auto sung = [&folder] (const char* oto, const char* lyric, juce::StringArray& missing, int pitch = 60, const char* map = "")
    {
        const auto bank = Voicebank::fromOto (u8 (oto), folder, map);
        // Between two sounds: the one after starts fresh, not from the vowel before the breath.
        const auto units = phonemize (*bank, { note (0, 1, pitch, "あ"), note (1, 1.4, pitch, lyric), note (1.4, 2, pitch, "か") }, missing);
        REQUIRE (units.size() == 3);
        CHECK (units[2].alias.endsWith (u8 ("か")));
        CHECK_FALSE (units[2].alias.startsWith ("a "));
        return units[1].alias;
    };

    juce::StringArray missing;
    CHECK (sung ("1.wav=- あ,0,0,0,0,0\n2.wav=a か,0,0,0,0,0\n3.wav=- か,0,0,0,0,0\n4.wav=息1,0,0,0,0,0\n", "br", missing) == u8 ("息1"));
    CHECK (sung ("1.wav=あ,0,0,0,0,0\n3.wav=か,0,0,0,0,0\n4.wav=breath 2,0,0,0,0,0\n", "AP", missing) == "breath 2");
    CHECK (sung ("1.wav=あ,0,0,0,0,0\n3.wav=か,0,0,0,0,0\n4.wav=- br,0,0,0,0,0\n", "息", missing) == "- br");
    // The one typed, if the bank has it; the one for the note's pitch.
    CHECK (sung ("1.wav=あ,0,0,0,0,0\n3.wav=か,0,0,0,0,0\n4.wav=息,0,0,0,0,0\n5.wav=吸,0,0,0,0,0\n", "吸", missing) == u8 ("吸"));
    CHECK (sung ("1.wav=あ,0,0,0,0,0\n3.wav=か,0,0,0,0,0\n4.wav=息,0,0,0,0,0\n5.wav=息_H,0,0,0,0,0\n", "br", missing, 72, "C5\t\t_H\n") == u8 ("息_H"));
    CHECK (missing.isEmpty());

    // None: silent and reported, not the lyric's vowel; a sound that ends a vowel in a breath, or
    // only starts with those letters, isn't one.
    CHECK (sung ("1.wav=あ,0,0,0,0,0\n3.wav=か,0,0,0,0,0\n4.wav=a息 R,0,0,0,0,0\n5.wav=bra,0,0,0,0,0\n6.wav=br ae,0,0,0,0,0\n7.wav=breathy,0,0,0,0,0\n", "br", missing).isEmpty());
    CHECK (missing == juce::StringArray { "br" });
}

TEST_CASE ("breaths: heard as recorded before the phrase, without a pitch")
{
    // The test voice with a breath of its own: half a second of quiet noise.
    TempFolder temp;
    REQUIRE (testVoiceFolder().copyDirectoryTo (temp.dir));
    {
        juce::AudioBuffer<float> audio (1, (int) (0.5 * voiceSampleRate));
        juce::Random random (3);
        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, 0.03f * (2.0f * random.nextFloat() - 1.0f));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (temp.dir.getChildFile ("breath.wav"));
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (voiceSampleRate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
    }
    const auto oto = temp.dir.getChildFile ("oto.ini");
    juce::MemoryBlock lines;
    REQUIRE (oto.loadFileAsData (lines));
    const juce::String line ("\r\nbreath.wav=br,0,50,0,0,0\r\n");
    lines.append (line.toRawUTF8(), line.getNumBytesAsUTF8());
    REQUIRE (oto.replaceWithData (lines.getData(), lines.getSize()));

    juce::String error;
    const auto bank = Voicebank::load (temp.dir, error);
    REQUIRE_MESSAGE (bank != nullptr, error);

    AnalysisCache cache;
    juce::StringArray missing;
    const auto r = renderPhrase (*bank, { note (1.0, 1.4, 60, "br"), note (1.4, 2.0, 60, "a") }, cache, missing);
    CHECK (missing.isEmpty());
    const auto breath = rms (r, 1.1, 1.3), vowel = rms (r, 1.6, 1.9);
    CHECK (breath > 0.004);
    CHECK (breath < 0.04);          // 0.017 as recorded: not levelled up to the singing
    CHECK (vowel > 3.0 * breath);
    CHECK (measuredPitch (r, 1.05, 1.3) == 0);
    CHECK (std::abs (cents (measuredPitch (r, 1.6, 1.9), 60)) < 25);
}

TEST_CASE ("a sound whose recording is missing, unreadable or too short is silent, and says so")
{
    TempFolder temp;
    makeTestVoicebank (temp.dir);
    const auto file = [&] (const char* name) { return temp.dir.getChildFile (u8 (name)); };
    REQUIRE (file ("か.wav").deleteFile());
    REQUIRE (file ("さ.wav").replaceWithText ("not a recording"));

    juce::String error;
    const auto bank = Voicebank::load (temp.dir, error);
    REQUIRE_MESSAGE (bank != nullptr, error);

    AnalysisCache cache;
    juce::StringArray missing;
    const Phrase phrase { note (1.0, 1.5, 60, "a"), note (1.5, 2.0, 60, "ka"), note (2.0, 2.5, 60, "sa"), note (2.5, 3.0, 60, "ka"), note (3.0, 3.5, 60, "i") };
    const auto r = renderPhrase (*bank, phrase, cache, missing);

    CHECK (missing.isEmpty()); // the bank has those sounds; only their recordings are gone
    CHECK (rms (r, 1.2, 1.4) > 0.05);
    CHECK (rms (r, 1.7, 1.9) < 0.002);
    CHECK (rms (r, 3.2, 3.4) > 0.05);

    REQUIRE (r.unplayable.size() == 2);
    CHECK (r.unplayable[0] == UnplayableSound { "ka", file ("か.wav").getFullPathName(), true });
    CHECK (r.unplayable[1] == UnplayableSound { "sa", file ("さ.wav").getFullPathName(), false });

    // Nothing but such sounds: no audio at all, and it still says why.
    const auto alone = renderPhrase (*bank, { note (1.0, 1.5, 60, "ka") }, cache, missing);
    CHECK (alone.audio.getNumSamples() == 0);
    CHECK (alone.unplayable.size() == 1);

    // A voice with everything in place lists none.
    CHECK (renderPhrase (*testVoice(), phrase, cache, missing).unplayable.empty());
}

TEST_CASE ("a recording put back in the voicebank is sung after the next edit")
{
    TempFolder temp;
    makeTestVoicebank (temp.dir);
    const auto recording = temp.dir.getChildFile (u8 ("か.wav")), away = temp.dir.getChildFile ("away.bin");
    REQUIRE (recording.moveFileTo (away));

    juce::String error;
    const auto bank = Voicebank::load (temp.dir, error);
    REQUIRE_MESSAGE (bank != nullptr, error);

    juce::SharedResourcePointer<VocalEngine> engine;
    TrackRenderer renderer;
    const std::vector<VocalNote> notes { note (0.0, 0.5, 60, "a"), note (0.5, 1.0, 60, "ka") };

    renderer.setScore (bank, notes);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    REQUIRE (renderer.getStatus().unplayable.size() == 1);
    CHECK (renderer.getStatus().unplayable.front().lyric == "ka");

    REQUIRE (away.moveFileTo (recording));
    renderer.setScore (bank, notes);
    REQUIRE (waitFor ([&] { const auto s = renderer.getStatus(); return s.isReady() && s.unplayable.empty(); }, 30000));
}

TEST_CASE ("after a very short note, a sound's vowel still starts on its note")
{
    // さ's preutterance (130 ms: the "s" before the vowel) doesn't fit after a 100 ms note, so
    // it is shortened. The start of the recording is skipped to match: the vowel lands on the
    // note as it does after a long note. (Before 19 Oct 2026 the recording played from its
    // start, so a VCV sound sang its leftover lead-in on the new note: "amazing" became
    // "ama-i-zing".)
    const auto bank = testVoice();
    AnalysisCache cache;
    juce::StringArray missing;

    const auto shortBefore = renderPhrase (*bank, { note (1.0, 1.5, 60, "a"), note (1.5, 1.6, 60, "i"), note (1.6, 2.2, 60, "sa") }, cache, missing);
    const auto longBefore = renderPhrase (*bank, { note (1.0, 1.1, 60, "a"), note (1.1, 1.6, 60, "i"), note (1.6, 2.2, 60, "sa") }, cache, missing);
    REQUIRE (missing.isEmpty());

    // The vowel is already sounding 20-70 ms into the note, as loud as after the long note.
    const auto vowelShort = rms (shortBefore, 1.62, 1.67), vowelLong = rms (longBefore, 1.62, 1.67);
    CHECK (vowelLong > 0.05);
    CHECK (vowelShort > 0.8 * vowelLong);
    CHECK (vowelShort < 1.25 * vowelLong);
    CHECK (std::abs (cents (measuredPitch (shortBefore, 1.62, 1.72), 60)) < 25);
}

TEST_CASE ("rendering can be cancelled, and a cancelled render analyses no more sounds")
{
    const auto bank = testVoice();
    AnalysisCache cache;
    juce::StringArray missing;
    std::atomic<bool> cancel { true };
    CHECK (renderPhrase (*bank, { note (0, 1, 60, "a"), note (1, 2, 62, "ka") }, cache, missing, &cancel).audio.getNumSamples() == 0);

    // Analysing a phrase's sounds is the slow part of a first render (seconds with a real VCV
    // bank, more on a busy PC). A cancelled render that went on analysing kept the vocal engine
    // waiting when it closed, and the engine freed its cache under it (the 7 Dec 2026 crash in
    // AnalysisCache::get; tools/vocal-stress teardown reproduces it).
    CHECK (cache.bytesUsed() == 0);
}

TEST_CASE ("levelling: a sound recorded quieter is sung as loud (within the levelling's limits)")
{
    // The gain: towards the target, at most 12 dB down and 9 dB up; none for an unvoiced sound.
    CHECK (levelGainDb (levelTargetDb) == doctest::Approx (0));
    CHECK (levelGainDb (levelTargetDb - 4) == doctest::Approx (4));
    CHECK (levelGainDb (-60) == doctest::Approx (levelMaxBoostDb));
    CHECK (levelGainDb (0) == doctest::Approx (-levelMaxCutDb));
    CHECK (levelGainDb (std::numeric_limits<double>::quiet_NaN()) == 0);

    // The test voice's あ, and a copy of it 6 dB quieter, as two sounds of one bank.
    TempFolder temp;
    const auto source = sharedTestVoicebank().getChildFile (juce::String::fromUTF8 ("あ.wav"));
    double rate = 0;
    auto audio = readAudio (source, &rate);
    REQUIRE (audio.getNumSamples() > 0);

    const auto writeCopy = [&] (const char* name, float gain)
    {
        auto copy = audio;
        copy.applyGain (gain);
        const auto file = temp.dir.getChildFile (name);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (copy, 0, copy.getNumSamples());
    };

    writeCopy ("loud.wav", 1.0f);
    writeCopy ("quiet.wav", 0.5f);
    const auto bank = Voicebank::fromOto ("loud.wav=a,20,60,-400,40,20\nquiet.wav=q,20,60,-400,40,20\n", temp.dir);
    REQUIRE ((bank->find ("a") != nullptr && bank->find ("q") != nullptr));

    AnalysisCache cache;
    const auto loud = cache.get (*bank->find ("a"));
    const auto quiet = cache.get (*bank->find ("q"));
    REQUIRE ((loud != nullptr && quiet != nullptr));
    REQUIRE_FALSE (std::isnan (loud->levelDb));
    CAPTURE (loud->levelDb);
    CHECK (loud->levelDb - quiet->levelDb == doctest::Approx (6.02).epsilon (0.02));

    // Both inside the limits here, so both are sung at the same loudness.
    REQUIRE (levelGainDb (quiet->levelDb) < levelMaxBoostDb);
    REQUIRE (levelGainDb (loud->levelDb) > -levelMaxCutDb);

    const auto rms = [&] (const char* lyric)
    {
        juce::StringArray missing;
        const auto r = renderPhrase (*bank, { note (0.2, 0.8, 60, lyric) }, cache, missing);
        REQUIRE (r.audio.getNumSamples() > 0);
        return (double) r.audio.getRMSLevel (0, 0, r.audio.getNumSamples());
    };

    const auto differenceDb = juce::Decibels::gainToDecibels (rms ("a") / rms ("q"));
    CAPTURE (differenceDb);
    CHECK (std::abs (differenceDb) < 0.5); // 6 dB apart as recorded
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

//==============================================================================
// The Vocal Editor's controls (M4)

namespace
{
    /** Where the energy of the audio between two times sits, in Hz (higher = brighter). */
    double spectralCentroid (const RenderedPhrase& r, double from, double to)
    {
        const auto first = (int) ((from - r.start) * voiceSampleRate);
        const auto count = (int) ((to - from) * voiceSampleRate);
        const auto* x = r.audio.getReadPointer (0) + first;
        double weighted = 0, total = 0;

        for (double hz = 100; hz <= 8000; hz += 25)
        {
            // Goertzel: the power at one frequency, Hann-windowed.
            const auto coefficient = 2.0 * std::cos (juce::MathConstants<double>::twoPi * hz / voiceSampleRate);
            double s1 = 0, s2 = 0;

            for (int i = 0; i < count; ++i)
            {
                const auto window = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / (count - 1));
                const auto s0 = x[i] * window + coefficient * s1 - s2;
                s2 = s1;
                s1 = s0;
            }

            const auto power = s1 * s1 + s2 * s2 - coefficient * s1 * s2;
            weighted += hz * power;
            total += power;
        }

        return total > 0 ? weighted / total : 0;
    }

    /** How periodic (voiced, not breathy) the audio is: the best normalised
        autocorrelation at a lag of one pitch period. 1 = perfectly periodic. */
    double periodicity (const RenderedPhrase& r, double from, double to, int midiNote)
    {
        const auto first = (int) ((from - r.start) * voiceSampleRate);
        const auto count = (int) ((to - from) * voiceSampleRate);
        const auto* x = r.audio.getReadPointer (0) + first;
        const auto period = voiceSampleRate / (440.0 * std::pow (2.0, (midiNote - 69) / 12.0));
        double best = 0;

        for (auto lag = (int) (period * 0.95); lag <= (int) (period * 1.05) + 1; ++lag)
        {
            double xy = 0, xx = 0, yy = 0;
            for (int i = 0; i + lag < count; ++i)
            {
                xy += x[i] * x[i + lag];
                xx += x[i] * x[i];
                yy += x[i + lag] * x[i + lag];
            }

            best = std::max (best, xy / std::sqrt (std::max (xx * yy, 1e-30)));
        }

        return best;
    }

    /** A long held あ at C4 from 0.5 s to 2.0 s, with the given expression. */
    RenderedPhrase singLongA (const Expression& expression, AnalysisCache& cache)
    {
        juce::StringArray missing;
        return renderPhrase (*testVoice(), { note (0.5, 2.0, 60, "a") }, expression, cache, missing);
    }

    Expression flatCurve (Param p, float value)
    {
        Expression e;
        e[p].points = { { 0.0, value }, { 3.0, value } };
        return e;
    }
}

TEST_CASE ("curves are straight lines between their points, and 0 outside them")
{
    Curve c;
    c.points = { { 1.0, 0.0f }, { 2.0, 1.0f }, { 3.0, -1.0f } };

    CHECK (c.valueAt (0.5) == 0.0f);
    CHECK (c.valueAt (1.5) == doctest::Approx (0.5));
    CHECK (c.valueAt (2.0) == doctest::Approx (1.0));
    CHECK (c.valueAt (2.75) == doctest::Approx (-0.5));
    CHECK (c.valueAt (3.5) == 0.0f);

    // A slice keeps the points either side of the range, so values inside it don't change.
    const auto s = c.slice (1.6, 1.8);
    CHECK (s.points.size() == 2);
    CHECK (s.valueAt (1.7) == doctest::Approx (c.valueAt (1.7)));
    CHECK (c.slice (5.0, 6.0).isEmpty());
    CHECK (c.slice (0.0, 0.5).isEmpty());
}

TEST_CASE ("auto-pitch strength: 0 sings flat steps, 1 is the default, 2 exaggerates")
{
    const Phrase phrase { note (0.0, 0.5, 60, "a"), note (0.5, 1.5, 64, "a") };

    // Flat: no glide and no vibrato; exactly the note's pitch everywhere.
    CHECK (pitchAt (phrase, 0.49, 0.0f) == 60.0);
    CHECK (pitchAt (phrase, 0.5, 0.0f) == 64.0);
    CHECK (pitchAt (phrase, 1.3, 0.0f) == 64.0);

    // Default: the glide has begun before the note and the long note has vibrato.
    CHECK (pitchAt (phrase, 0.49, 1.0f) > 60.0);
    double widest1 = 0, widest2 = 0;
    for (double t = 1.0; t < 1.4; t += 0.005)
    {
        widest1 = std::max (widest1, std::abs (pitchAt (phrase, t, 1.0f) - 64.0));
        widest2 = std::max (widest2, std::abs (pitchAt (phrase, t, 2.0f) - 64.0));
    }

    CHECK (widest1 == doctest::Approx (0.22).epsilon (0.05));
    CHECK (widest2 == doctest::Approx (0.44).epsilon (0.05));
}

TEST_CASE ("glides that run into each other: the pitch never jumps, and still gets to every note")
{
    // Three quick notes, each glided into for longer than it lasts.
    Phrase phrase { note (0.0, 0.1, 60, "a"), note (0.1, 0.2, 64, "a"), note (0.2, 0.6, 67, "a") };
    phrase[1].expression.glide = phrase[2].expression.glide = 0.3f;

    double fastest = 0, last = basePitchAt (phrase, 0.0), highest = last;
    for (double t = 0.001; t < 0.6; t += 0.001)
    {
        const auto pitch = basePitchAt (phrase, t);
        fastest = std::max (fastest, std::abs (pitch - last));
        highest = std::max (highest, pitch);
        last = pitch;
    }
    CHECK (fastest < 0.1);      // semitones in a millisecond (it was 2)
    CHECK (highest == doctest::Approx (67.0));
    CHECK (last == doctest::Approx (67.0));

    // The automatic glides at twice their size overlap too.
    phrase[1].expression = phrase[2].expression = {};
    last = basePitchAt (phrase, 0.0, 2.0f);
    fastest = 0;
    for (double t = 0.001; t < 0.6; t += 0.001)
    {
        const auto pitch = basePitchAt (phrase, t, 2.0f);
        fastest = std::max (fastest, std::abs (pitch - last));
        last = pitch;
    }
    CHECK (fastest < 0.15);
}

TEST_CASE ("note expression sets vibrato depth, rate and delay, and the glide into a note")
{
    auto shortNote = note (0.5, 0.8, 64, "a");    // too short for automatic vibrato
    Phrase phrase { note (0.0, 0.5, 60, "a"), shortNote };
    CHECK (pitchAt (phrase, 0.7) == doctest::Approx (64.0));

    SUBCASE ("vibrato on a short note, starting at once")
    {
        phrase[1].expression.vibratoDepth = 1.0f;
        phrase[1].expression.vibratoRate = 8.0f;
        phrase[1].expression.vibratoDelay = 0.0f;

        double widest = 0;
        int crossings = 0;
        auto previous = 0.0;
        for (double t = 0.6; t < 0.74; t += 0.001)
        {
            const auto deviation = pitchAt (phrase, t) - basePitchAt (phrase, t);
            widest = std::max (widest, std::abs (deviation));
            crossings += (deviation > 0) != (previous > 0) ? 1 : 0;
            previous = deviation;
        }

        CHECK (widest > 0.6);
        CHECK (crossings >= 2); // 8 Hz: about two zero crossings in 0.14 s
    }

    SUBCASE ("no vibrato on a long note")
    {
        Phrase longNote { note (0.0, 2.0, 60, "a") };
        longNote[0].expression.vibratoDepth = 0.0f;
        for (double t = 0.0; t < 2.0; t += 0.01)
            CHECK (pitchAt (longNote, t) == 60.0);
    }

    SUBCASE ("a slow glide")
    {
        phrase[1].expression.glide = 0.26f; // 0.1 s before the note, 0.16 s after
        CHECK (basePitchAt (phrase, 0.39) == 60.0);
        CHECK (basePitchAt (phrase, 0.5) > 60.5);
        CHECK (basePitchAt (phrase, 0.5) < 63.5);
        CHECK (basePitchAt (phrase, 0.67) == 64.0);
    }
}

TEST_CASE ("a drawn pitch curve moves the sung pitch by its cents")
{
    AnalysisCache cache;
    Expression zero;
    zero.strength = 0.0f; // no vibrato, so the measurement is steady
    auto up = flatCurve (Param::pitch, 100.0f);
    up.strength = 0.0f;

    const auto plain = singLongA (zero, cache);
    const auto raised = singLongA (up, cache);

    CHECK (std::abs (cents (measuredPitch (plain, 0.8, 1.6), 60)) < 20);
    CHECK (std::abs (cents (measuredPitch (raised, 0.8, 1.6), 61)) < 20);

    // The editor gets the same lines it should draw.
    const auto frame = (size_t) ((1.0 - raised.start) / (framePeriodMs / 1000.0));
    CHECK (raised.basePitch[frame] == doctest::Approx (60.0));
    CHECK (raised.pitch[frame] == doctest::Approx (61.0));
}

TEST_CASE ("volume, gender, tension and breath change the sound the way they say")
{
    AnalysisCache cache;
    const auto plain = singLongA ({}, cache);
    const auto from = 0.8, to = 1.6;

    SUBCASE ("volume -6 dB halves the level")
    {
        const auto quieter = singLongA (flatCurve (Param::volume, -6.0f), cache);
        CHECK (rms (quieter, from, to) / rms (plain, from, to) == doctest::Approx (0.5).epsilon (0.05));
    }

    SUBCASE ("gender moves the formants: deeper is darker, younger brighter; the pitch stays")
    {
        const auto deeper = singLongA (flatCurve (Param::gender, 0.8f), cache);
        const auto younger = singLongA (flatCurve (Param::gender, -0.8f), cache);
        const auto centroid = spectralCentroid (plain, from, to);
        INFO ("centroids: plain " << centroid << ", deeper " << spectralCentroid (deeper, from, to) << ", younger " << spectralCentroid (younger, from, to));

        CHECK (spectralCentroid (deeper, from, to) < centroid * 0.92);
        CHECK (spectralCentroid (younger, from, to) > centroid * 1.08);
        CHECK (std::abs (cents (measuredPitch (deeper, from, to), 60)) < 30);
    }

    SUBCASE ("tension: pressed is brighter, soft is darker, at about the same loudness")
    {
        const auto pressed = singLongA (flatCurve (Param::tension, 0.8f), cache);
        const auto soft = singLongA (flatCurve (Param::tension, -0.8f), cache);
        const auto centroid = spectralCentroid (plain, from, to);

        CHECK (spectralCentroid (pressed, from, to) > centroid * 1.1);
        CHECK (spectralCentroid (soft, from, to) < centroid * 0.9);
        CHECK (rms (pressed, from, to) / rms (plain, from, to) == doctest::Approx (1.0).epsilon (0.5));
    }

    SUBCASE ("breath makes the voice noisier")
    {
        const auto breathy = singLongA (flatCurve (Param::breath, 0.9f), cache);
        INFO ("periodicity: plain " << periodicity (plain, from, to, 60) << ", breathy " << periodicity (breathy, from, to, 60));
        CHECK (periodicity (breathy, from, to, 60) < periodicity (plain, from, to, 60) - 0.05);
    }

    SUBCASE ("a curve only changes the time it is drawn over")
    {
        Expression e;
        e[Param::volume].points = { { 1.2, -20.0f }, { 1.6, -20.0f } };
        const auto partly = singLongA (e, cache);
        CHECK (rms (partly, 0.8, 1.1) == doctest::Approx (rms (plain, 0.8, 1.1)).epsilon (0.01));
        CHECK (rms (partly, 1.3, 1.5) < rms (plain, 1.3, 1.5) * 0.2);
    }
}

TEST_CASE ("a rendered phrase reports which sound each note starts, and where")
{
    AnalysisCache cache;
    juce::StringArray missing;
    const auto r = renderPhrase (*testVoice(), { note (1.0, 1.5, 60, "a"), note (1.5, 2.0, 64, "ka"), note (2.0, 2.5, 64, "+") }, cache, missing);

    REQUIRE (r.phonemes.size() == 2); // "+" extends か
    CHECK (r.phonemes[0].note == 0);
    CHECK (r.phonemes[1].note == 1);
    CHECK (r.phonemes[1].alias == u8 ("か"));
    CHECK (r.phonemes[1].begin < 1.5); // the consonant starts before the note
    CHECK (r.pitch.size() == r.basePitch.size());
    CHECK ((double) r.pitch.size() == doctest::Approx (r.audio.getNumSamples() / (voiceSampleRate * framePeriodMs / 1000.0)).epsilon (0.01));
}

TEST_CASE ("converting a sound to another rate: the same tone at the same moment, and nothing else")
{
    const auto errorOf = [] (double fromRate, double toRate, double hz, bool heard)
    {
        std::vector<float> in ((size_t) fromRate);
        for (size_t i = 0; i < in.size(); ++i)
            in[i] = (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / fromRate);

        const auto out = SincResampler::convert (in.data(), (int) in.size(), fromRate, toRate);
        CHECK (std::abs ((double) out.size() - toRate) <= 1.0);

        double sum = 0;
        const auto first = out.size() / 4, last = out.size() * 3 / 4;
        for (auto i = first; i < last; ++i)
            sum += juce::square (out[i] - (heard ? std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / toRate) : 0.0));
        return juce::Decibels::gainToDecibels (std::sqrt (2.0 * sum / (double) (last - first)), -200.0);
    };

    CHECK (errorOf (44100, 48000, 1000, true) < -80.0);
    CHECK (errorOf (44100, 48000, 15000, true) < -80.0);
    CHECK (errorOf (48000, 44100, 15000, true) < -80.0);
    CHECK (errorOf (96000, 44100, 10000, true) < -80.0);
    CHECK (errorOf (96000, 44100, 30000, false) < -80.0); // more than 44.1 kHz holds: not heard as 14.1 kHz
}

TEST_CASE ("a voicebank sound recorded at 48 or 96 kHz is read at the same moment as one at 44.1 kHz")
{
    // A voice that swells and fades around 300 ms, written exactly at each rate. Where its analysis
    // puts it: the middle of the energy of its frames.
    const auto middleMs = [] (double rate)
    {
        TempFolder temp;
        OtoEntry sound;
        sound.file = temp.dir.getChildFile ("a.wav");
        juce::AudioBuffer<float> audio (1, (int) (0.6 * rate));

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            const auto t = i / rate;
            double v = 0;
            for (int harmonic = 1; harmonic <= 12; ++harmonic)
                v += std::sin (juce::MathConstants<double>::twoPi * 220.0 * harmonic * t) / harmonic;
            audio.setSample (0, i, (float) (0.3 * v * std::exp (-0.5 * juce::square ((t - 0.3) / 0.04))));
        }

        {
            std::unique_ptr<juce::OutputStream> stream (sound.file.createOutputStream().release());
            auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
            REQUIRE (writer != nullptr);
            REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
        }

        const auto analysis = AnalysisCache::analyse (sound);
        REQUIRE (analysis != nullptr);
        double energy = 0, moment = 0;

        for (int frame = 0; frame < analysis->frames; ++frame)
        {
            double e = 0;
            for (int bin = 0; bin < analysis->bins; ++bin)
                e += std::exp ((double) analysis->logSpectrum[(size_t) (frame * analysis->bins + bin)]);
            energy += e;
            moment += e * frame * framePeriodMs;
        }

        return moment / energy;
    };

    const auto at44 = middleMs (44100.0);
    CHECK (std::abs (middleMs (48000.0) - at44) < 0.3);
    CHECK (std::abs (middleMs (96000.0) - at44) < 0.3);
}

} // namespace label::test
