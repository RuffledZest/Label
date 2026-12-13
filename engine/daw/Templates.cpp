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

juce::Result replaceBundle (const juce::File& target, const std::function<juce::Result (const juce::File&)>& write)
{
    const auto staging = target.getParentDirectory().getChildFile (".saving");
    const auto fresh = staging.getChildFile (target.getFileName());
    const auto old = staging.getChildFile (target.getFileName() + ".old");
    const auto tidy = [&] { if (staging.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0) staging.deleteFile(); };

    // Leftovers from a save cut short (a crash): a half-written new one goes; an old one moved
    // aside but never replaced is the template itself, so it goes back first.
    fresh.deleteRecursively();
    if (old.exists() && ! target.exists() && ! old.moveFileTo (target))
        return juce::Result::fail ("An earlier copy of " + target.getFileNameWithoutExtension() + " is in " + old.getFullPathName()
                                   + " and couldn't be put back. Move it into " + target.getParentDirectory().getFullPathName() + ".");
    old.deleteRecursively();
    if (! staging.createDirectory())
        return juce::Result::fail ("Couldn't create " + staging.getFullPathName());

    if (auto result = write (fresh); result.failed())
    {
        fresh.deleteRecursively();
        tidy();
        return result;
    }

    const auto failed = [&] (const juce::String& why) {
        fresh.deleteRecursively();
        tidy();
        return juce::Result::fail (why);
    };
    const bool replacing = target.exists();
    if (replacing && ! target.moveFileTo (old))
        return failed ("Couldn't replace " + target.getFileNameWithoutExtension() + " (is a file in it open?).");
    if (! fresh.moveFileTo (target))
    {
        if (replacing && ! old.moveFileTo (target))
            return failed ("Couldn't save " + target.getFileNameWithoutExtension() + ", and the old one is now in " + old.getFullPathName() + ".");
        return failed ("Couldn't save " + target.getFileNameWithoutExtension() + ".");
    }

    old.deleteRecursively();
    tidy();
    return juce::Result::ok();
}

} // namespace label::templates
