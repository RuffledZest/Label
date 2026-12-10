// English UTAU banks recorded in ARPAsing (engine/vocal/english/Arpasing; Vocal Pro step 3).
#include <doctest.h>

#include "TestHelpers.h"
#include "TestVoice.h"
#include "vocal/english/Arpasing.h"
#include "vocal/utau/Synthesizer.h"
#include "vocal/utau/Voicebank.h"

using namespace label::vocal;

namespace
{
    VocalNote note (double start, double end, int pitch, const char* lyric)
    {
        return { start, end, pitch, juce::String::fromUTF8 (lyric), 1.0f };
    }

    /** An ARPAsing bank with the joins "sing now", "amazing" and "sweet" need, optionally with
        prefix.map text ("C4" after every alias). Sounds into a vowel have a 100 ms lead-in. */
    std::shared_ptr<const Voicebank> arpasingBank (const juce::String& suffix = {}, juce::StringArray leaveOut = {})
    {
        juce::String oto;
        int file = 0;

        for (const char* alias : { "- s", "s ih", "ih ng", "ng n", "n aw", "aw -", "ng -",
                                   "- aa", "aa -", "s aa", "aa s", "s t", "iy -", "- ih",
                                   "- ah", "ah m", "m ey", "ey z", "z ih",
                                   "s w", "w iy", "iy t", "t -" })
        {
            if (leaveOut.contains (alias))
                continue;

            const auto intoVowel = juce::String (alias).endsWith ("ih") || juce::String (alias).endsWith ("aw")
                                || juce::String (alias).endsWith ("ey") || juce::String (alias).endsWith ("iy")
                                || juce::String (alias).endsWith ("aa");
            oto << juce::String (file++) << ".wav=" << alias << suffix << ",0,50,0," << (intoVowel ? "100" : "40") << ",20\n";
        }

        const auto map = suffix.isEmpty() ? juce::String() : "C4\t\t" + suffix + "\n";
        return Voicebank::fromOto (oto, juce::File::getCurrentWorkingDirectory(), map);
    }

    juce::String lyricsOf (const std::vector<VocalNote>& notes)
    {
        juce::StringArray l;
        for (const auto& n : notes)
            l.add (n.lyric);
        return l.joinIntoString (" | ");
    }

    const VocalNote* find (const std::vector<VocalNote>& notes, const char* lyric)
    {
        for (const auto& n : notes)
            if (n.lyric == lyric)
                return &n;

        return nullptr;
    }

    /** Pieces follow one another: each ends where the next starts. */
    bool contiguous (const std::vector<VocalNote>& notes)
    {
        for (size_t i = 1; i < notes.size(); ++i)
            if (std::abs (notes[i].start - notes[i - 1].end) > 1e-9 || notes[i].start <= notes[i - 1].start)
                return false;

        return true;
    }
}

TEST_CASE ("ARPAsing: a bank is recognised by its English joins, at its prefix.map pitches too")
{
    CHECK (english::isArpasing (*arpasingBank()));
    CHECK (english::isArpasing (*arpasingBank ("C4")));

    juce::String japanese;
    for (const char* alias : { "- か", "a か", "か", "- さ", "さ", "a -", "- a" })
        japanese << "x.wav=" << juce::String::fromUTF8 (alias) << ",0,0,0,0,0\n";

    CHECK_FALSE (english::isArpasing (*Voicebank::fromOto (japanese, juce::File::getCurrentWorkingDirectory())));
}

TEST_CASE ("ARPAsing: words become the bank's joins, each vowel on its note")
{
    const auto bank = arpasingBank();
    const auto out = english::toArpasing ({ note (0.5, 1.0, 60, "Sing"), note (1.0, 1.5, 62, "now") }, *bank);

    CHECK (lyricsOf (out) == "- s | s ih | ih ng | ng n | n aw | aw -");
    CHECK (contiguous (out));

    // The vowels' sounds land on the beats; the lead-in carries the consonant before it.
    REQUIRE (find (out, "s ih") != nullptr);
    CHECK (find (out, "s ih")->start == doctest::Approx (0.5));
    CHECK (find (out, "n aw")->start == doctest::Approx (1.0));
    CHECK (find (out, "n aw")->pitch == 62);

    // "ng" and "n" are sung at the end of "sing", on its pitch, as consonants only: "n" starts
    // where "n aw"'s lead-in does (100 ms), "ng" a consonant's length before.
    const auto* ng = find (out, "ih ng");
    const auto* n = find (out, "ng n");
    REQUIRE ((ng != nullptr && n != nullptr));
    CHECK (n->start == doctest::Approx (0.9));
    CHECK (ng->start == doctest::Approx (0.84));
    CHECK (ng->pitch == 60);
    CHECK ((ng->consonantOnly && n->consonantOnly && find (out, "- s")->consonantOnly));
    CHECK_FALSE (find (out, "s ih")->consonantOnly);

    // Into silence in the last note's end; the line still ends with the note.
    CHECK (find (out, "aw -")->start > 1.0);
    CHECK (out.back().end == doctest::Approx (1.5));
}

TEST_CASE ("ARPAsing: a word over several notes, a cluster before a vowel, a final consonant")
{
    const auto bank = arpasingBank();

    SUBCASE ("amazing on three notes: a vowel per note")
    {
        const auto out = english::toArpasing ({ note (0, 0.5, 60, "amazing"), note (0.5, 1, 62, "+"), note (1, 1.5, 64, "+") }, *bank);
        CHECK (lyricsOf (out) == "- ah | ah m | m ey | ey z | z ih | ih ng | ng -");
        CHECK (find (out, "- ah")->start == doctest::Approx (0));
        CHECK (find (out, "m ey")->start == doctest::Approx (0.5));
        CHECK (find (out, "z ih")->start == doctest::Approx (1.0));
        CHECK (contiguous (out));
    }

    SUBCASE ("a held vowel changes pitch on its extra notes")
    {
        const auto out = english::toArpasing ({ note (0, 0.5, 60, "now"), note (0.5, 1, 62, "+") }, *bank);
        CHECK (lyricsOf (out) == "n aw | + | aw -");
        CHECK (out[1].pitch == 62);
    }

    SUBCASE ("sweet: s and w before the beat, t after the vowel")
    {
        const auto out = english::toArpasing ({ note (1, 2, 60, "sweet") }, *bank);
        CHECK (lyricsOf (out) == "- s | s w | w iy | iy t | t -");
        CHECK (find (out, "w iy")->start == doctest::Approx (1.0));
        CHECK (find (out, "s w")->start < 1.0);
        CHECK (find (out, "- s")->start < find (out, "s w")->start);
        CHECK (find (out, "iy t")->start > 1.4); // the vowel keeps most of the note
        CHECK (contiguous (out));
    }
}

TEST_CASE ("ARPAsing: gaps, missing joins, prefix.map pitches and other lyrics")
{
    SUBCASE ("a gap ends one line and starts the next")
    {
        const auto out = english::toArpasing ({ note (0, 0.5, 60, "sing"), note (1.0, 1.5, 60, "now") }, *arpasingBank());
        CHECK (lyricsOf (out) == "- s | s ih | ih ng | ng - | n aw | aw -");
    }

    SUBCASE ("a join the bank lacks is left out; the sound before carries on")
    {
        const auto out = english::toArpasing ({ note (0.5, 1.0, 60, "sing"), note (1.0, 1.5, 62, "now") },
                                              *arpasingBank ({}, { "ng n" }));
        CHECK (lyricsOf (out) == "- s | s ih | ih ng | n aw | aw -");
    }

    SUBCASE ("names are written without the prefix.map text (the phonemizer adds it)")
    {
        const auto out = english::toArpasing ({ note (0.5, 1.0, 60, "sing") }, *arpasingBank ("C4"));
        CHECK (lyricsOf (out) == "- s | s ih | ih ng | ng -");
    }

    SUBCASE ("kana, rests and a lone + pass through")
    {
        const auto out = english::toArpasing ({ note (0, 0.5, 60, "R"), note (0.5, 1, 60, "あ") }, *arpasingBank());
        CHECK (lyricsOf (out) == juce::String::fromUTF8 ("R | あ"));
    }

    SUBCASE ("forBank picks ARPAsing for an English bank")
    {
        const auto out = english::forBank ({ note (0.5, 1.0, 60, "sing") }, *arpasingBank());
        CHECK (lyricsOf (out).startsWith ("- s"));
    }
}

TEST_CASE ("ARPAsing: the user's sound edits stay with the sound they were made on")
{
    auto sing = note (0.5, 1.0, 60, "sing");
    sing.source = 7;
    sing.sounds = { SoundEdit { "- s", 0, 0 }, SoundEdit { "s ih", 30, 0 } };

    const auto out = english::toArpasing ({ sing }, *arpasingBank());
    REQUIRE (out.size() == 4);
    CHECK (out[0].sounds.size() == 1);
    CHECK (out[1].sounds.size() == 1);
    CHECK (out[1].sounds.front().leadMs == doctest::Approx (30));
    CHECK (out[2].sounds.empty());
}

TEST_CASE ("ARPAsing golden audio: an English line sung with an English bank's own sounds")
{
    // The synthetic English test voice (TestVoice.h). If this fails after an intended change to
    // the conversion or the renderer, listen to both files, then update the reference with
    // LABEL_UPDATE_GOLDEN=1 and commit it.
    juce::String error;
    const auto bank = Voicebank::load (label::test::sharedTestEnglishVoicebank(), error);
    REQUIRE_MESSAGE (bank != nullptr, error);
    REQUIRE (english::isArpasing (*bank));

    const auto converted = english::forBank ({ note (0.5, 1.0, 62, "sing"), note (1.0, 1.25, 64, "a"),
                                               note (1.25, 1.75, 65, "song"), note (1.75, 2.5, 67, "now") }, *bank);
    CHECK (lyricsOf (converted) == "- s | s ih | ih ng | ng ah | ah s | s ao | ao ng | ng n | n aw | aw -");

    const auto phrases = splitPhrases (converted);
    REQUIRE (phrases.size() == 1);

    AnalysisCache cache;
    juce::StringArray missing;
    const auto r = renderPhrase (*bank, phrases.front(), cache, missing);
    CHECK (missing.isEmpty()); // every sound is the bank's own: nothing sung from Japanese
    REQUIRE (r.audio.getNumSamples() > 0);

    const auto golden = juce::File (LABEL_GOLDEN_DIR).getChildFile ("english-arpasing.wav");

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

    const auto reference = label::test::readAudio (golden);
    REQUIRE (reference.getNumSamples() == r.audio.getNumSamples());

    // As signal-to-difference: compilers may differ in the last bits.
    double signal = 0, difference = 0;
    for (int i = 0; i < reference.getNumSamples(); ++i)
    {
        const auto s = (double) reference.getSample (0, i);
        const auto d = s - r.audio.getSample (0, i);
        signal += s * s;
        difference += d * d;
    }

    CHECK (10.0 * std::log10 (signal / std::max (difference, 1e-30)) > 50.0);
}

// Opt-in, for "this word sounds wrong" with a real English bank (never in the repository):
//   LABEL_DIAGNOSE_ARPASING=<bank folder> LABEL_DIAGNOSE_ARPASING_LINE="C5 1.5 take|A4 .5 a|A4 1 cup"
//   [LABEL_DIAGNOSE_ARPASING_BPM=80] LabelTests -tc="ARPAsing: what a real bank*"
// prints each sound the line becomes: where it sits, which oto entry sings it, and its timing numbers.
TEST_CASE ("ARPAsing: what a real bank sings for a line (LABEL_DIAGNOSE_ARPASING)")
{
    const auto folder = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_ARPASING", {});

    if (folder.isEmpty())
        return;

    juce::String error;
    const auto bank = Voicebank::load (juce::File (folder), error);
    REQUIRE_MESSAGE (bank != nullptr, error);

    const auto beat = 60.0 / juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_ARPASING_BPM", "80").getDoubleValue();
    std::vector<VocalNote> notes;
    double at = 1.0;

    for (const auto& item : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_ARPASING_LINE", {}), "|", ""))
    {
        const auto parts = juce::StringArray::fromTokens (item.trim(), " ", "");
        REQUIRE (parts.size() == 3);
        const auto length = parts[1].getDoubleValue() * beat;
        notes.push_back (note (at, at + length, Voicebank::noteNumberFromName (parts[0]), parts[2].toRawUTF8()));
        at += length;
    }

    for (const auto& n : english::toArpasing (notes, *bank))
    {
        const auto& affix = bank->affixFor (n.pitch);
        const auto* oto = bank->find (affix.prefix + n.lyric + affix.suffix);
        if (oto == nullptr)
            oto = bank->find (n.lyric);

        MESSAGE (juce::String (n.start, 3) << "-" << juce::String (n.end, 3) << "  " << n.pitch << "  " << n.lyric.paddedRight (' ', 8)
                 << (n.consonantOnly ? " [consonant]" : "            ")
                 << (oto == nullptr ? juce::String ("  MISSING")
                                    : "  " + oto->alias + "  pre " + juce::String (oto->preutterance, 1) + "  ovl " + juce::String (oto->overlap, 1)
                                          + "  cons " + juce::String (oto->consonant, 1) + "  cutoff " + juce::String (oto->cutoff, 1) + "  " + oto->file.getFileName()));
    }
}
