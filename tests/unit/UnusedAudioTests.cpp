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
