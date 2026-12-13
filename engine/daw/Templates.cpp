#include "daw/Templates.h"

#include "daw/AppFolders.h"

namespace label::templates
{

const std::vector<BuiltIn>& builtIns()
{
    static const std::vector<BuiltIn> list {
        { "song", "Song", "A vocal with keys, bass and a pad", { { "vocal", "" }, { "instrument", "keys" }, { "instrument", "bass" }, { "instrument", "pad" } } },
        { "vocal", "Vocal only", "One vocal track", { { "vocal", "" } } },
        { "instrumental", "Instrumental", "Keys, bass, lead and pad", { { "instrument", "keys" }, { "instrument", "bass" }, { "instrument", "lead" }, { "instrument", "pad" } } },
    };
    return list;
}

const BuiltIn* findBuiltIn (const juce::String& id)
{
    for (const auto& t : builtIns())
        if (id == t.id)
            return &t;
    return nullptr;
}

juce::File folder()
{
    return localDataFolder().getChildFile ("Templates");
}

juce::Array<juce::File> userTemplates()
{
    auto found = folder().findChildFiles (juce::File::findDirectories, false, "*." LABEL_PROJECT_EXTENSION);
    found.sort();
    return found;
}

juce::File bundleFor (const juce::String& id)
{
    if (! id.startsWith ("user:"))
        return {};

    const auto name = cleanName (id.fromFirstOccurrenceOf ("user:", false, false));
    return name.isEmpty() ? juce::File() : folder().getChildFile (name + "." LABEL_PROJECT_EXTENSION);
}

juce::String cleanName (const juce::String& name)
{
    return juce::File::createLegalFileName (name.trim()).trim().trimCharactersAtStart (".").substring (0, 80);
}

} // namespace label::templates
