// A song in one ZIP (daw/SongPackage): written, unpacked, and ZIPs that shouldn't be trusted.
#include "TestHelpers.h"
#include "daw/Project.h"
#include "daw/SongPackage.h"
#include "daw/StoredZip.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::String utf8 (const char* text)    { return juce::String::fromUTF8 (text); }

    /** A ZIP with text files. */
    juce::File zipOf (const juce::File& target, const std::vector<std::pair<juce::String, juce::String>>& entries)
    {
        juce::FileOutputStream out (target);
        REQUIRE (out.openedOk());
        StoredZip zip (out);
        for (const auto& [name, text] : entries)
        {
            juce::MemoryInputStream in (text.toRawUTF8(), text.getNumBytesAsUTF8(), false);
            REQUIRE (zip.add (in, name));
        }
        REQUIRE (zip.finish());
        return target;
    }

    juce::StringArray filesIn (const juce::File& folder)
    {
        juce::StringArray names;
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, true))
            names.add (f.getRelativePathFrom (folder).replaceCharacter ('\\', '/'));
        names.sort (false);
        return names;
    }
}

TEST_CASE ("song ZIP: a song goes in and comes out the same, its cache and versions left out")
{
    TempFolder temp;
    const auto song = temp.dir.getChildFile (utf8 ("曲 No. 1, demo.label"));
    REQUIRE (song.getChildFile ("audio/takes").createDirectory());
    REQUIRE (song.getChildFile (utf8 ("audio/ボーカル #1.wav")).replaceWithText ("vocal"));
    REQUIRE (song.getChildFile ("audio/takes/a.wav").replaceWithText ("take"));
    for (const auto* folder : { "cache", "versions", "freeze" })
    {
        REQUIRE (song.getChildFile (folder).createDirectory());
        REQUIRE (song.getChildFile (folder).getChildFile ("x.wav").replaceWithText (folder));
    }

    const auto zip = temp.dir.getChildFile ("Sent.zip");
    REQUIRE (songpackage::write ({ utf8 ("曲 No. 1, demo"), "{\"a\": 1}", { "Teto" }, {}, songpackage::filesOf (song, juce::JSON::parse (juce::String::fromUTF8 (R"({ "clips": [ "audio/ボーカル #1.wav", "audio/takes/a.wav" ] })"))) }, zip, {}).wasOk());
    CHECK (songpackage::isPackage (zip));

    // Any ZIP program sees the same names and contents.
    juce::ZipFile read (zip);
    juce::StringArray names;
    for (int i = 0; i < read.getNumEntries(); ++i)
        names.add (read.getEntry (i)->filename);
    CHECK (names.contains ("About this song.txt"));
    CHECK (names.contains (utf8 ("曲 No. 1, demo.label/audio/ボーカル #1.wav")));
    const std::unique_ptr<juce::InputStream> note (read.createStreamForEntry (read.getIndexOfFileName ("About this song.txt")));
    REQUIRE (note != nullptr);
    const auto text = note->readEntireStreamAsString();
    CHECK (text.contains ("- Teto"));
    CHECK_FALSE (text.contains ("plugins"));

    const auto there = temp.dir.getChildFile ("There");
    REQUIRE (there.createDirectory());
    juce::File bundle;
    REQUIRE (songpackage::unpack (zip, there, bundle, {}).wasOk());
    CHECK (bundle == there.getChildFile (utf8 ("曲 No. 1, demo.label")));
    auto expected = juce::StringArray { utf8 ("audio/ボーカル #1.wav"), "audio/takes/a.wav", "freeze/x.wav", "project.json" };
    expected.sort (false);
    CHECK (filesIn (bundle) == expected);
    CHECK (bundle.getChildFile (utf8 ("audio/ボーカル #1.wav")).loadFileAsString() == "vocal");
    CHECK (bundle.getChildFile ("project.json").loadFileAsString() == "{\"a\": 1}");

    // Again: beside the first, not over it.
    juce::File second;
    REQUIRE (songpackage::unpack (zip, there, second, {}).wasOk());
    CHECK (second != bundle);
    CHECK (bundle.isDirectory());
}

TEST_CASE ("song ZIP: nothing is written outside the song's folder")
{
    TempFolder temp;
    const auto there = temp.dir.getChildFile ("There");
    REQUIRE (there.createDirectory());
    const auto zip = zipOf (temp.dir.getChildFile ("Bad.zip"),
                            { { "S.label/project.json", "{}" }, { "S.label/audio/ok.wav", "ok" }, { "S.label/audio/../../../out.txt", "out" }, { "S.label/../up.txt", "up" },
                              { "S.label/audio/C:/x.wav", "drive" }, { "S.label/audio\\..\\..\\back.txt", "back" }, { "S.label/run.exe", "exe" }, { "/abs.txt", "abs" }, { "Other/audio/y.wav", "other" } });
    juce::File bundle;
    REQUIRE (songpackage::unpack (zip, there, bundle, {}).wasOk());
    CHECK (filesIn (bundle) == juce::StringArray { "audio/ok.wav", "project.json" });
    CHECK (filesIn (temp.dir) == juce::StringArray { "Bad.zip", "There/S.label/audio/ok.wav", "There/S.label/project.json" });
}

TEST_CASE ("song ZIP: other ZIPs and damaged ones say so and leave nothing")
{
    TempFolder temp;
    const auto there = temp.dir.getChildFile ("There");
    REQUIRE (there.createDirectory());
    juce::File bundle;

    const auto other = zipOf (temp.dir.getChildFile ("Photos.zip"), { { "a.jpg", "a" }, { "deep/er/project.json", "{}" } });
    CHECK_FALSE (songpackage::isPackage (other));
    CHECK (songpackage::unpack (other, there, bundle, {}).getErrorMessage() == "Photos.zip has no " LABEL_PRODUCT_NAME " song in it.");

    const auto text = temp.dir.getChildFile ("Text.zip");
    REQUIRE (text.replaceWithText ("not a zip"));
    CHECK_FALSE (songpackage::isPackage (text));

    // Zipped again from inside the folder: still a song, under the ZIP's name.
    const auto inside = zipOf (temp.dir.getChildFile ("Mine.zip"), { { "project.json", "{}" }, { "audio/a.wav", "a" } });
    CHECK (songpackage::isPackage (inside));
    REQUIRE (songpackage::unpack (inside, there, bundle, {}).wasOk());
    CHECK (bundle.getFileName() == "Mine.label");

    CHECK (songpackage::unpack (inside, there, bundle, [] { return true; }).failed());
    CHECK (there.getNumberOfChildFiles (juce::File::findDirectories) == 1);
}
