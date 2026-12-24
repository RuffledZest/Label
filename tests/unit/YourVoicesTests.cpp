// The voices offered in a vocal track's voice menu (engine/daw/YourVoices.h).
#include "TestHelpers.h"
#include "daw/YourVoices.h"

using namespace label;
using namespace label::test;

TEST_CASE ("your voices: the last chosen first, no doubles, kept in the settings")
{
    TempFolder temp;
    const auto file = temp.dir.getChildFile ("Test.settings");
    const auto folder = [&] (const juce::String& name) { return temp.dir.getChildFile (name); };
    const auto voice = [&] (const juce::String& name, const char* kind = "utau") { return yourvoices::Voice { folder (name).getFullPathName(), name, kind }; };
    const auto kana = juce::String::fromUTF8 ("歌声");
    juce::PropertiesFile::Options options;

    {
        juce::PropertiesFile settings (file, options);
        CHECK (yourvoices::list (settings).empty());
        yourvoices::add (settings, voice ("A"));
        yourvoices::add (settings, voice (kana, "diffsinger"));
        yourvoices::add (settings, voice ("A"));
        REQUIRE (settings.save());
    }

    juce::PropertiesFile settings (file, options);
    auto voices = yourvoices::list (settings);
    REQUIRE (voices.size() == 2);
    CHECK (voices[0].name == "A");
    CHECK (voices[0].kind == "utau");
    CHECK (voices[1].path == folder (kana).getFullPathName());
    CHECK (voices[1].name == kana);
    CHECK (voices[1].kind == "diffsinger");

    yourvoices::forget (settings, folder ("A"));
    CHECK (yourvoices::list (settings).size() == 1);

    for (int i = 0; i < yourvoices::maxVoices + 2; ++i)
        yourvoices::add (settings, voice ("Voice " + juce::String (i)));
    voices = yourvoices::list (settings);
    CHECK ((int) voices.size() == yourvoices::maxVoices);
    CHECK (voices[0].name == "Voice " + juce::String (yourvoices::maxVoices + 1));

    settings.setValue (yourvoices::settingName(), "not a list");
    CHECK (yourvoices::list (settings).empty());
}
