// A singing voice's ZIP (daw/VoiceZip): file names in Shift-JIS and from a Mac, where the voice is in it,
// and what is left out.
#include "TestHelpers.h"
#include "daw/VoiceZip.h"
#include "vocal/utau/TextEncoding.h"
#include "vocal/utau/Voicebank.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

    struct Item { std::string name, data; int flags = 0, method = 0; std::string extra; };

    /** A ZIP with names as raw bytes, as other programs write them. */
    juce::File zipOf (const juce::File& target, const std::vector<Item>& items)
    {
        juce::MemoryOutputStream out, list;
        for (const auto& i : items)
        {
            const auto at = (int) out.getPosition();
            const auto crc = [&]
            {
                juce::uint32 c = 0xffffffff;
                for (const auto ch : i.data)
                {
                    c ^= (juce::uint8) ch;
                    for (int k = 0; k < 8; ++k)
                        c = (c >> 1) ^ ((c & 1) != 0 ? 0xedb88320u : 0u);
                }
                return (int) ~c;
            }();
            const auto common = [&] (juce::OutputStream& o)
            {
                o.writeShort (20);
                o.writeShort ((short) i.flags);
                o.writeShort ((short) i.method);
                o.writeInt (0);
                o.writeInt (crc);
                o.writeInt ((int) i.data.size());
                o.writeInt ((int) i.data.size());
                o.writeShort ((short) i.name.size());
            };
            out.writeInt (0x04034b50);
            common (out);
            out.writeShort (0);
            out.write (i.name.data(), i.name.size());
            out.write (i.data.data(), i.data.size());

            list.writeInt (0x02014b50);
            list.writeShort (20);
            common (list);
            list.writeShort ((short) i.extra.size());
            list.writeShort (0);
            list.writeShort (0);
            list.writeShort (0);
            list.writeInt (0);
            list.writeInt (at);
            list.write (i.name.data(), i.name.size());
            list.write (i.extra.data(), i.extra.size());
        }
        const auto at = (int) out.getPosition();
        out << list.getMemoryBlock();
        out.writeInt (0x06054b50);
        out.writeInt (0);
        out.writeShort ((short) items.size());
        out.writeShort ((short) items.size());
        out.writeInt ((int) list.getDataSize());
        out.writeInt (at);
        out.writeShort (0);
        REQUIRE (target.replaceWithData (out.getData(), out.getDataSize()));
        return target;
    }

    juce::File installed (const juce::File& zip, const juce::File& parent)
    {
        juce::File voice;
        const auto result = voicezip::install (zip, parent, voice, {});
        INFO (result.getErrorMessage().toStdString());
        REQUIRE (result.wasOk());
        return voice;
    }

    // In Shift-JIS: the folder 歌声, and か.wav and が.wav.
    const std::string singerSjis = "\x89\xcc\x90\xba", kaSjis = "\x82\xa9", gaSjis = "\x82\xaa";
}

TEST_CASE ("voice ZIP: names in Shift-JIS come out right, and the voicebank finds its sounds")
{
    TempFolder temp;
    const auto zip = zipOf (temp.dir.getChildFile ("Voice.zip"),
                            { { singerSjis + "/oto.ini", kaSjis + ".wav=" + kaSjis + ",0,50,0,20,10\r\n" + gaSjis + ".wav=" + gaSjis + ",0,50,0,20,10\r\n" },
                              { singerSjis + "/" + kaSjis + ".wav", "ka" }, { singerSjis + "/" + gaSjis + ".wav", "ga" }, { singerSjis + "/character.txt", "name=Uta\r\n" },
                              { singerSjis + "/resampler.exe", "MZ" }, { singerSjis + "/Install.BAT", "del" }, { "__MACOSX/" + singerSjis + "/._oto.ini", "x" } });
    CHECK (voicezip::isVoice (zip));

    const auto parent = temp.dir.getChildFile ("Label Voices");
    const auto voice = installed (zip, parent);
    CHECK (voice == parent.getChildFile (utf8 ("歌声")));
    CHECK (voice.getChildFile (utf8 ("か.wav")).loadFileAsString() == "ka");
    CHECK (voice.getChildFile (utf8 ("が.wav")).loadFileAsString() == "ga");
    CHECK (voice.getNumberOfChildFiles (juce::File::findFiles) == 4);
    CHECK (parent.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1);

    juce::String error;
    for (const auto& entry : vocal::parseOto (vocal::readVoicebankText (voice.getChildFile ("oto.ini")), voice))
        CHECK (entry.file.existsAsFile());

    // The same ZIP again is the same voice; a newer one goes beside it.
    CHECK (installed (zip, parent) == voice);
    CHECK (parent.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1);
    const auto newer = zipOf (temp.dir.getChildFile ("Newer.zip"), { { singerSjis + "/oto.ini", "a.wav=a,0,50,0,20,10" }, { singerSjis + "/a.wav", "longer" } });
    CHECK (installed (newer, parent) != voice);
    CHECK (voice.getChildFile (utf8 ("か.wav")).existsAsFile());
}

TEST_CASE ("voice ZIP: names from a Mac, flagged UTF-8 and with a Unicode copy")
{
    TempFolder temp;
    // か and a voicing mark, は and a half-voicing one, as a Mac writes が and ぱ.
    const auto mac = zipOf (temp.dir.getChildFile ("Mac.zip"), { { "oto.ini", "" }, { "\xe3\x81\x8b\xe3\x82\x99.wav", "ga" }, { "\xe3\x81\xaf\xe3\x82\x9a.wav", "pa" } });
    const auto voice = installed (mac, temp.dir.getChildFile ("Voices"));
    CHECK (voice.getFileName() == "Mac");
    CHECK (voice.getChildFile (utf8 ("が.wav")).existsAsFile());
    CHECK (voice.getChildFile (utf8 ("ぱ.wav")).existsAsFile());

    // One name says it's UTF-8, another is Shift-JIS with a Unicode copy.
    const std::string copy = std::string ("\x75\x70\x0c\x00\x01\x00\x00\x00\x00", 9) + "\xe3\x81\x82.wav";
    const auto mixed = zipOf (temp.dir.getChildFile ("Mixed.zip"), { { "oto.ini", "" }, { "\xe3\x81\x84.wav", "i", 1 << 11 }, { "?.wav", "a", 0, 0, copy } });
    const auto other = installed (mixed, temp.dir.getChildFile ("Voices"));
    CHECK (other.getChildFile (utf8 ("い.wav")).existsAsFile());
    CHECK (other.getChildFile (utf8 ("あ.wav")).existsAsFile());

    CHECK (vocal::joinKanaMarks (utf8 ("ウ\xe3\x82\x99 ハ\xe3\x82\x99 ホ\xe3\x82\x9a つ\xe3\x82\x99 ん\xe3\x82\x99")) == utf8 ("ヴ バ ポ づ ん\xe3\x82\x99"));
}

TEST_CASE ("voice ZIP: the voice's own folder is found")
{
    TempFolder temp;
    const auto parent = temp.dir.getChildFile ("Voices");
    const auto folderOf = [&] (const char* zip, const std::vector<Item>& items) { return installed (zipOf (temp.dir.getChildFile (zip), items), parent).getRelativePathFrom (parent).replaceCharacter ('\\', '/'); };

    CHECK (folderOf ("Flat.zip", { { "oto.ini", "" }, { "a.wav", "a" } }) == "Flat");
    CHECK (folderOf ("Beside.zip", { { "readme.txt", "hi" }, { "Singer/oto.ini", "" } }) == "Beside/Singer");
    CHECK (folderOf ("Pitches.zip", { { "Teto/character.txt", "name=T" }, { "Teto/C4/oto.ini", "" }, { "Teto/F4/oto.ini", "" } }) == "Teto");
    CHECK (folderOf ("One pitch.zip", { { "Rin/character.txt", "name=R" }, { "Rin/A3/oto.ini", "" } }) == "Rin");
    CHECK (folderOf ("Models.zip", { { "Rei/dspitch/dsconfig.yaml", "a: 1" }, { "Rei/dsconfig.yaml", "a: 1" }, { "Rei/dsdur/dsconfig.yaml", "a: 1" } }) == "Rei");
}

TEST_CASE ("voice ZIP: others are refused with a reason, and nothing gets out of the folder")
{
    TempFolder temp;
    const auto parent = temp.dir.getChildFile ("Voices");
    const auto refused = [&] (const juce::File& zip)
    {
        juce::File voice;
        const auto result = voicezip::install (zip, parent, voice, {});
        CHECK (result.failed());
        CHECK (parent.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
        return result.getErrorMessage();
    };

    const auto photos = zipOf (temp.dir.getChildFile ("Photos.zip"), { { "a.jpg", "a" } });
    CHECK_FALSE (voicezip::isVoice (photos));
    CHECK (refused (photos).contains ("no voice"));
    const auto text = temp.dir.getChildFile ("Text.zip");
    REQUIRE (text.replaceWithText ("not a zip"));
    CHECK_FALSE (voicezip::isVoice (text));
    CHECK (refused (text).contains ("no voice"));
    CHECK (refused (zipOf (temp.dir.getChildFile ("Locked.zip"), { { "oto.ini", "x", 1 } })).contains ("password"));
    CHECK (refused (zipOf (temp.dir.getChildFile ("Lzma.zip"), { { "oto.ini", "x", 0, 14 } })).contains ("packed in a way"));

    const auto voice = installed (zipOf (temp.dir.getChildFile ("Bad.zip"), { { "V/oto.ini", "" }, { "V/../../out.txt", "x" }, { "/abs.txt", "x" }, { "V\\..\\..\\back.txt", "x" }, { "C:/drive.txt", "x" } }), parent);
    CHECK (voice.getFileName() == "V");
    CHECK (voice.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1);
    CHECK (parent.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1);
    CHECK_FALSE (temp.dir.getChildFile ("out.txt").exists());
}
