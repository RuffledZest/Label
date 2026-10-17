// English lyrics sung with a Japanese voicebank (engine/vocal/english).
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/Vocals.h"
#include "vocal/english/English.h"
#include "vocal/utau/Voicebank.h"

using namespace label;
using namespace label::test;
using namespace label::vocal;

namespace
{
    juce::String u8 (const char* text)    { return juce::String::fromUTF8 (text); }

    VocalNote note (double start, double end, int pitch, const char* lyric)
    {
        return { start, end, pitch, u8 (lyric), 1.0f };
    }

    /** A bank with the usual Japanese CV sounds plus the loanword ones (うぃ, てぃ). */
    std::shared_ptr<const Voicebank> japaneseBank()
    {
        juce::String oto;
        for (const char* alias : { "あ", "い", "う", "え", "お", "か", "く", "ぐ", "さ", "し", "す", "せ", "と", "な", "ん", "ら", "れ", "ろ",
                                   "ま", "め", "うぃ", "てぃ", "ざ", "ず", "ぜ", "は", "へ", "ほ", "ど", "じ", "だ" })
            oto << juce::String::fromUTF8 (alias) << ".wav=" << juce::String::fromUTF8 (alias) << ",0,0,0,0,0\n";
        return Voicebank::fromOto (oto, juce::File::getCurrentWorkingDirectory());
    }

    juce::String lyricsOf (const std::vector<VocalNote>& notes)
    {
        juce::StringArray l;
        for (const auto& n : notes)
            l.add (n.lyric);
        return l.joinIntoString (" ");
    }
}

TEST_CASE ("English words are found in the pronouncing dictionary, others spelled out")
{
    CHECK (english::pronounce ("Amazing") == std::vector<std::string> { "AH", "M", "EY", "Z", "IH", "NG" });
    CHECK (english::pronounce ("don't").size() == 4);
    CHECK_FALSE (english::pronounce ("zorbleflax").empty()); // not a word: spelling rules
}

TEST_CASE ("English words split into syllables")
{
    const auto amazing = english::syllables ("amazing");
    REQUIRE (amazing.size() == 3);
    CHECK (amazing[0].vowel == "AH");
    CHECK (amazing[1].onset == std::vector<std::string> { "M" });
    CHECK (amazing[2].coda == std::vector<std::string> { "NG" });

    const auto sweet = english::syllables ("sweet");
    REQUIRE (sweet.size() == 1);
    CHECK (sweet[0].onset == std::vector<std::string> { "S", "W" });
    CHECK (sweet[0].coda == std::vector<std::string> { "T" });

    CHECK (english::syllables ("winter")[0].coda == std::vector<std::string> { "N" }); // win-ter
}

TEST_CASE ("an English line splits one word per note, with + for further syllables")
{
    CHECK (english::splitLyrics ("Amazing grace, how sweet!") == juce::StringArray { "Amazing", "+", "+", "grace", "how", "sweet" }); // as typed
    CHECK (english::splitLyrics (u8 ("さくら hello R")) == juce::StringArray { u8 ("さ"), u8 ("く"), u8 ("ら"), "hello", "+", "R" });
    CHECK (english::splitLyrics ("a-ma-zing") == juce::StringArray { "amazing", "+", "+" });
    CHECK (english::isWord ("don't"));
    CHECK_FALSE (english::isWord (u8 ("か")));
    CHECK_FALSE (english::isWord ("+"));
}

TEST_CASE ("an English note becomes the Japanese sounds that sing it, in time")
{
    const auto bank = japaneseBank();

    SUBCASE ("sweet: s just before the beat, wee on it, then a t without a vowel")
    {
        const auto out = english::toJapanese ({ note (1.0, 2.0, 60, "sweet") }, *bank);
        CHECK (lyricsOf (out) == u8 ("す うぃ と"));
        REQUIRE (out.size() == 3);
        CHECK (out.front().start < 1.0);
        CHECK (out[1].start == doctest::Approx (1.0));
        CHECK (out.back().end == doctest::Approx (2.0));
        for (size_t i = 1; i < out.size(); ++i)
            CHECK (out[i].start == doctest::Approx (out[i - 1].end)); // no gaps
        CHECK (out[1].length() > 0.7); // the vowel gets most of the note

        // The s and the t are consonants only ("s-wee-t", not "su-wee-to").
        CHECK (out[0].consonantOnly);
        CHECK_FALSE (out[1].consonantOnly);
        CHECK (out[2].consonantOnly);
    }

    SUBCASE ("that: a d sound, and a final t without a vowel; nasals are still sung")
    {
        const auto out = english::toJapanese ({ note (0.0, 1.0, 60, "that"), note (1.0, 2.0, 60, "sound") }, *bank);
        CHECK (lyricsOf (out).startsWith (u8 ("だ と")));
        CHECK (out[1].consonantOnly);
        CHECK_FALSE (std::any_of (out.begin(), out.end(), [] (const auto& n) { return n.lyric == u8 ("ん") && n.consonantOnly; }));
    }

    SUBCASE ("a leading consonant borrows time from the sound before, so the vowel is on the beat")
    {
        const auto out = english::toJapanese ({ note (0.0, 1.0, 60, "a"), note (1.0, 2.0, 62, "sweet") }, *bank);
        REQUIRE (out.size() == 4);
        CHECK (out[1].lyric == u8 ("す"));
        CHECK (out[1].start < 1.0);
        CHECK (out[2].start == doctest::Approx (1.0)); // うぃ on the beat
        CHECK (out[1].pitch == 62);                    // sung at the pitch of its own word
    }

    SUBCASE ("a word over several notes: one syllable each, the last held")
    {
        const auto out = english::toJapanese ({ note (0, 1, 60, "amazing"), note (1, 2, 62, "+"), note (2, 3, 64, "+"), note (3, 4, 62, "+") }, *bank);
        CHECK (lyricsOf (out) == u8 ("あ め い じ + ん")); // a | may | zing (held), ending on ng
        CHECK (out.back().lyric == u8 ("ん"));
        CHECK (out.back().end == doctest::Approx (4.0));
    }

    SUBCASE ("more syllables than notes share the last note")
    {
        const auto out = english::toJapanese ({ note (0, 1, 60, "amazing") }, *bank);
        CHECK (out.front().start == doctest::Approx (0.0));
        CHECK (out.back().end == doctest::Approx (1.0));
        CHECK (lyricsOf (out).startsWith (u8 ("あ め")));
    }

    SUBCASE ("kana, rests and their sources pass through")
    {
        auto kanaNote = note (0, 1, 60, "か");
        kanaNote.source = 7;
        const auto out = english::toJapanese ({ kanaNote, note (1, 2, 60, "R") }, *bank);
        CHECK (lyricsOf (out) == u8 ("か R"));
        CHECK (out[0].source == 7);
    }
}

TEST_CASE ("a vocal track sings English lyrics when set to English, and saves the language")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
    auto* voice = vocals::pluginOf (*track);
    voice->setVoiceFolder (sharedTestVoicebank(), nullptr);
    voice->setLanguage ("en", nullptr);

    auto clip = track->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
    const char* words[] { "sing", "now" };  // sounds the test voice has: し ん, な う
    for (int i = 0; i < 2; ++i)
        vocals::setLyric (*clip->getSequence().addNote (60 + i * 2, tracktion::BeatPosition::fromBeats (i), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr),
                          words[i], nullptr);

    CHECK (vocals::updateRenderer (*track).isEmpty());
    auto& renderer = voice->getRenderer();
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    CHECK (renderer.getStatus().missing.isEmpty());

    // Each English note reports all the sounds it sings.
    juce::StringArray sung;
    for (const auto& p : renderer.getPhonemes())
        sung.add (p.alias);
    CHECK (sung.joinIntoString (" ") == u8 ("し ん な う"));

    const auto json = song->toJson();
    CHECK (json["tracks"][0]["language"].toString() == "en");
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (vocals::pluginOf (*te::getAudioTracks (reopened->getEdit())[0])->getLanguage() == "en");
}
