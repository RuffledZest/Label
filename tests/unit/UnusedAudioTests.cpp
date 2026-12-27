// Audio no clip, take, pad or sampler of a song plays any more (daw/UnusedAudio).
#include "TestHelpers.h"
#include "daw/SongPackage.h"
#include "daw/UnusedAudio.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::StringArray namesOf (const std::vector<juce::File>& files)
    {
        juce::StringArray names;
        for (const auto& f : files)
            names.add (f.getFileName());
        names.sort (false);
        return names;
    }
}

TEST_CASE ("unused audio: what the song, its saved file and its earlier versions use is told apart")
{
    TempFolder temp;
    const auto song = temp.dir.getChildFile ("Song.label");
    REQUIRE (song.getChildFile ("audio").createDirectory());
    REQUIRE (song.getChildFile ("versions").createDirectory());
    const auto japanese = juce::String::fromUTF8 ("声 1.wav");
    for (const auto& name : { juce::String ("clip.wav"), juce::String ("take.wav"), juce::String ("Kick.WAV"), juce::String ("saved.wav"), juce::String ("old.wav"), juce::String ("gone.wav"), japanese })
        REQUIRE (song.getChildFile ("audio").getChildFile (name).replaceWithText ("x"));
    REQUIRE (song.getChildFile ("project.json").replaceWithText (R"({ "tracks": [ { "source": "audio/saved.wav" } ] })"));
    REQUIRE (song.getChildFile ("versions/20261224T024512.123Z.json").replaceWithText (R"({ "tracks": [ { "source": "audio/old.wav" } ] })"));
    REQUIRE (song.getChildFile ("versions/20261224T034512.123Z.json").replaceWithText (R"({ "tracks": [ { "source": "audio/clip.wav" } ] })"));

    auto* pads = new juce::DynamicObject();
    pads->setProperty ("file", "audio/" + japanese);
    auto* plugin = new juce::DynamicObject();
    plugin->setProperty ("pads", juce::JSON::toString (juce::Array<juce::var> { juce::var (pads) })); // JSON in a string, its letters escaped
    plugin->setProperty ("state", "<SOUND file=\"C:\\Songs\\Song.label\\audio\\kick.wav\"/>");
    auto project = juce::JSON::parse (R"({ "tracks": [ { "source": "audio/clip.wav", "takes": [ { "source": "audio/take.wav" } ] } ] })");
    project.getDynamicObject()->setProperty ("plugin", juce::var (plugin));

    const auto found = unusedaudio::find (song, project);
    CHECK (namesOf (found.unused) == juce::StringArray { "gone.wav" });
    CHECK (namesOf (found.onlyInVersions) == juce::StringArray { "old.wav" });
    CHECK (found.versions == juce::StringArray { "20261224T024512.123Z.json" });

    // A song sent as a ZIP takes only what it plays now.
    juce::StringArray sent;
    for (const auto& [file, path] : songpackage::filesOf (song, project))
        sent.add (path);
    CHECK (sent.size() == 4);
    CHECK (sent.contains ("audio/take.wav"));
    CHECK_FALSE (sent.contains ("audio/gone.wav"));
    CHECK_FALSE (sent.contains ("audio/saved.wav"));
}

TEST_CASE ("a file whose name has an apostrophe or an ampersand isn't taken for unused")
{
    TempFolder temp;
    const auto song = temp.dir.getChildFile ("Song.label");
    REQUIRE (song.getChildFile ("audio").createDirectory());
    for (const auto* name : { "Bob's Vox Take 1.wav", "Rock & Roll's.wav", "It's gone.wav" })
        REQUIRE (song.getChildFile ("audio").getChildFile (name).replaceWithText ("x"));

    const auto project = juce::JSON::parse (R"({ "tracks": [ { "source": "audio/Bob's Vox Take 1.wav" } ],
                                                "state": "<SOUND file='C:/Song.label/audio/Rock &amp; Roll&apos;s.wav'/>" })");
    CHECK (namesOf (unusedaudio::find (song, project).unused) == juce::StringArray { "It's gone.wav" });
    CHECK (unusedaudio::countRecordings (song, project) == 1);
}

TEST_CASE ("the recordings a song plays are counted, by the names Label gives them")
{
    TempFolder temp;
    const auto song = temp.dir.getChildFile ("Song.label");
    REQUIRE (song.getChildFile ("audio").createDirectory());
    for (const auto* name : { "Vocal Take 1.wav", "Vocal Take 2.wav", "Take 5.wav", "2 Drums.wav", "Vocal Take 3.wav" })
        REQUIRE (song.getChildFile ("audio").getChildFile (name).replaceWithText ("x"));

    // Take 3 was deleted from the song; the other two files were brought in.
    const auto project = juce::JSON::parse (R"({ "tracks": [ { "source": "audio/Vocal Take 1.wav", "takes": [ { "source": "audio/Vocal Take 2.wav" } ] },
                                                             { "source": "audio/Take 5.wav" }, { "source": "audio/2 Drums.wav" } ] })");
    CHECK (unusedaudio::countRecordings (song, project) == 2);
    CHECK (unusedaudio::countRecordings (temp.dir.getChildFile ("None.label"), project) == 0);
}
