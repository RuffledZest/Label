// A voice's terms (vocal/core/VoiceTerms): which files count as its readme/terms/licence/credits,
// Shift-JIS decoding, the vocoder's licence (bundled or shared), "non-commercial" spotted in a
// licence, the fingerprint that brings terms back after an update, and a song's credits.
#include "TestHelpers.h"

#include "vocal/core/VoiceTerms.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::File write (const juce::File& folder, const juce::String& relative, const juce::String& text)
    {
        const auto f = folder.getChildFile (relative);
        f.getParentDirectory().createDirectory();
        REQUIRE (f.replaceWithText (text, false, false, "\n"));
        return f;
    }

    /** Shift-JIS bytes for "利用規約: 商用利用OK" (UTAU readmes are often Shift-JIS). */
    juce::File writeShiftJis (const juce::File& file)
    {
        const unsigned char bytes[] = { 0x97, 0x98, 0x97, 0x70, 0x8b, 0x4b, 0x96, 0xf1, ':', ' ',
                                        0x8f, 0xa4, 0x97, 0x70, 0x97, 0x98, 0x97, 0x70, 'O', 'K' };
        file.getParentDirectory().createDirectory();
        REQUIRE (file.replaceWithData (bytes, sizeof (bytes)));
        return file;
    }

    juce::StringArray namesOf (const std::vector<vocal::VoiceDocument>& docs)
    {
        juce::StringArray names;
        for (const auto& d : docs)
            names.add (d.name);
        return names;
    }
}

TEST_CASE ("Voice terms: which files are a voice's readme, terms, licence or credits")
{
    for (const auto* yes : { "readme.txt", "README.md", "Read Me.txt", "terms.txt", "LICENSE", "LICENSE.md", "licence.txt",
                             "credits.txt", "credit.txt", "NOTICE.txt", "COPYING", "tos.txt" })
    {
        CAPTURE (yes);
        CHECK (vocal::isVoiceDocumentName (yes));
    }

    CHECK (vocal::isVoiceDocumentName (juce::String::fromUTF8 ("利用規約.txt")));
    CHECK (vocal::isVoiceDocumentName (juce::String::fromUTF8 ("使用許諾条件.txt")));
    CHECK (vocal::isVoiceDocumentName (juce::String::fromUTF8 ("りどみ.txt")));

    for (const auto* no : { "oto.ini", "character.txt", "prefix.map", "dsconfig.yaml", "photos.txt", "Data Credits.xlsx",
                            "readme.url", "phonemes.txt", "dictionary-en.txt" })
    {
        CAPTURE (no);
        CHECK_FALSE (vocal::isVoiceDocumentName (no));
    }

    CHECK_FALSE (vocal::isVoiceDocumentName (juce::String::fromUTF8 ("log（開発履歴）.txt")));
}

TEST_CASE ("Voice terms: a licence that says non-commercial is spotted; one that allows both isn't")
{
    CHECK (vocal::nonCommercialLineIn ("CC-BY-NC 4.0 License for \"tgm_hifigan\"\n\nYou are free to:") == "CC-BY-NC 4.0 License for \"tgm_hifigan\"");
    CHECK (vocal::nonCommercialLineIn ("Attribution-NonCommercial-ShareAlike 4.0 International").isNotEmpty());
    CHECK (vocal::nonCommercialLineIn ("For non-commercial use only.").isNotEmpty());
    CHECK (vocal::nonCommercialLineIn (juce::String::fromUTF8 ("商用利用不可です。")).isNotEmpty());

    CHECK (vocal::nonCommercialLineIn ("Apache License\nVersion 2.0, January 2004\nTERMS AND CONDITIONS FOR USE").isEmpty());
    CHECK (vocal::nonCommercialLineIn ("Free for commercial and non-commercial use.").isEmpty());
    CHECK (vocal::nonCommercialLineIn ("MIT License\nPermission is hereby granted, free of charge").isEmpty());
}

TEST_CASE ("Voice terms: a UTAU voicebank's name, author, web and documents (Shift-JIS too), terms first")
{
    TempFolder temp;
    const auto bank = temp.dir.getChildFile ("Test Bank");
    write (bank, "character.txt", "name=Test Bank\nauthor=Someone\nweb=https://example.com/bank\nimage=icon.bmp\n");
    write (bank, "oto.ini", "a.wav=a,0,100,-200,50,20\n");
    write (bank, "readme.txt", "Thanks for downloading.\n");
    writeShiftJis (bank.getChildFile (juce::String::fromUTF8 ("利用規約.txt")));
    write (bank, "extra/credits.txt", "Recorded by Someone\nArt by Another\n");
    write (bank, "extra/notes.txt", "not a document");

    const auto terms = vocal::readVoiceTerms (bank, {});
    CHECK (terms.name == "Test Bank");
    CHECK (terms.author == "Someone");
    CHECK (terms.web == "https://example.com/bank");
    CHECK_FALSE (terms.diffSinger);
    CHECK_FALSE (terms.hasVocoder);

    // The voice's own folder first (terms, then readme), then its subfolders.
    const auto names = namesOf (terms.documents);
    CAPTURE (names.joinIntoString (", "));
    REQUIRE (names.size() == 3);
    CHECK (names[0] == juce::String::fromUTF8 ("利用規約.txt"));
    CHECK (names[1] == "readme.txt");
    CHECK (names[2] == "credits.txt");
    CHECK (terms.documents[0].text == juce::String::fromUTF8 ("利用規約: 商用利用OK"));
    CHECK (terms.credits == "Recorded by Someone\nArt by Another");
}

TEST_CASE ("Voice terms: a DiffSinger voice's vocoder, bundled or shared, and a non-commercial licence")
{
    TempFolder temp;
    const auto voice = temp.dir.getChildFile ("DS Voice");
    write (voice, "character.yaml", "name: DS Voice v1\nauthor: 'Voice Maker'\nsinger_type: diffsinger\n");
    write (voice, "dsconfig.yaml", "phonemes: phonemes.txt\nvocoder: shared_hifigan\n");
    write (voice, "terms.txt", "Free to use, commercial use OK.\n");
    write (voice, "credit.txt", "Voice by Voice Maker\n");

    SUBCASE ("bundled in dsvocoder/, with a CC BY-NC licence in a documents folder")
    {
        write (voice, "dsvocoder/vocoder.yaml", "name: tuned_hifigan\nmodel: tuned.onnx\n");
        write (voice, "dsvocoder/documents/LICENSE.txt", "CC-BY-NC 4.0 License for \"tuned_hifigan\"\n");
        write (voice, "dsvocoder/documents/readme.txt", "Distribute with your voice for non-commercial use.\n");

        const auto terms = vocal::readVoiceTerms (voice, {});
        CHECK (terms.name == "DS Voice v1");
        CHECK (terms.author == "Voice Maker");
        CHECK (terms.diffSinger);
        REQUIRE (terms.hasVocoder);
        CHECK (terms.vocoder.bundled);
        CHECK (terms.vocoder.name == "tuned_hifigan");
        CHECK (terms.vocoder.nonCommercial);
        CHECK (terms.vocoder.nonCommercialLine == "CC-BY-NC 4.0 License for \"tuned_hifigan\"");   // the licence before the readme
        // The vocoder's files aren't listed as the voice's own.
        CHECK (namesOf (terms.documents).joinIntoString (",") == "terms.txt,credit.txt");

        const auto credits = vocal::songCredits ({ terms }, "Label");
        CAPTURE (credits);
        CHECK (credits.contains ("Voice: DS Voice v1 (DiffSinger)\nAuthor: Voice Maker"));
        CHECK (credits.contains ("Vocoder: tuned_hifigan (comes with the voice); its licence: CC-BY-NC 4.0"));
        CHECK (credits.contains ("Voice by Voice Maker"));
        CHECK (credits.endsWith ("Made with Label\n"));
    }

    SUBCASE ("shared, from the vocoders folder, Apache-licensed")
    {
        const auto vocoders = temp.dir.getChildFile ("Vocoders");
        write (vocoders, "shared_hifigan/vocoder.yaml", "name: shared_hifigan\n");
        write (vocoders, "shared_hifigan/LICENSE", "Apache License\nVersion 2.0, January 2004\n");

        const auto terms = vocal::readVoiceTerms (voice, vocoders);
        REQUIRE (terms.hasVocoder);
        CHECK_FALSE (terms.vocoder.bundled);
        CHECK (terms.vocoder.folder == vocoders.getChildFile ("shared_hifigan"));
        CHECK (namesOf (terms.vocoder.documents).joinIntoString (",") == "LICENSE");
        CHECK_FALSE (terms.vocoder.nonCommercial);

        // Not installed: named, with no folder and nothing to read.
        const auto missing = vocal::readVoiceTerms (voice, temp.dir.getChildFile ("Elsewhere"));
        CHECK (missing.vocoder.name == "shared_hifigan");
        CHECK (missing.vocoder.folder == juce::File());
        CHECK (missing.vocoder.documents.empty());
    }
}

TEST_CASE ("Voice terms: the fingerprint changes when a document does, so updated terms are shown again")
{
    TempFolder temp;
    const auto bank = temp.dir.getChildFile ("Bank");
    write (bank, "oto.ini", "");
    const auto readme = write (bank, "readme.txt", "Version 1 terms.");

    const auto first = vocal::readVoiceTerms (bank, {}).fingerprint;
    CHECK (first == vocal::readVoiceTerms (bank, {}).fingerprint);

    write (bank, "readme.txt", "Version 2 terms, longer than before.");
    CHECK (vocal::readVoiceTerms (bank, {}).fingerprint != first);

    // A folder that isn't there: its name, nothing else, no throw.
    const auto gone = vocal::readVoiceTerms (temp.dir.getChildFile ("Gone"), {});
    CHECK (gone.name == "Gone");
    CHECK (gone.documents.empty());
}

TEST_CASE ("Voice terms: a song's credits list each voice once, then the app")
{
    vocal::VoiceTerms a, b;
    a.name = "Bank A";
    a.web = "https://example.com/a";
    b.name = "Voice B";
    b.diffSinger = true;
    b.hasVocoder = true;
    b.vocoder.name = "hifigan";
    b.credits = "Thanks to everyone.";

    CHECK (vocal::songCredits ({ a, b }, "Label")
           == "Voice: Bank A (UTAU)\nWeb: https://example.com/a\n\nVoice: Voice B (DiffSinger)\nVocoder: hifigan\n\nThanks to everyone.\n\nMade with Label\n");
    CHECK (vocal::songCredits ({}, "Label") == "Made with Label\n");
}
