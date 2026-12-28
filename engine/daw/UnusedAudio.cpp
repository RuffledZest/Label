#include "daw/UnusedAudio.h"

#include "daw/SongVersions.h"

namespace label::unusedaudio
{

namespace
{
    void collect (const juce::var& value, std::set<juce::String>& names)
    {
        if (auto* object = value.getDynamicObject())
        {
            for (const auto& property : object->getProperties())
                collect (property.value, names);
        }
        else if (auto* array = value.getArray())
        {
            for (const auto& item : *array)
                collect (item, names);
        }
        else if (value.isString())
        {
            const auto text = value.toString();
            // Settings kept as JSON inside a string (a drum kit's pads).
            if (text.startsWithChar ('{') || text.startsWithChar ('['))
                if (const auto inner = juce::JSON::parse (text); inner.isObject() || inner.isArray())
                    return collect (inner, names);

            // A path, or a longer text with paths in it (a plugin's XML, its letters escaped). An apostrophe
            // may end a path there, or be in a file's name ("Bob's Vox Take 1.wav"), and an escaped quote
            // may be either too: every reading counts.
            const auto unescaped = [] (const juce::String& t)
            {
                return t.replace ("&apos;", "'").replace ("&quot;", "\"").replace ("&lt;", "<").replace ("&gt;", ">").replace ("&amp;", "&");
            };

            for (const auto& reading : { text, unescaped (text) })
                for (const auto* ends : { "/\\\"<>|\r\n", "/\\\"'<>|\r\n" })
                    for (const auto& part : juce::StringArray::fromTokens (reading, ends, {}))
                        if (part.containsChar ('.'))
                            names.insert (unescaped (part).trim().toLowerCase());
        }
    }
}

std::set<juce::String> namesIn (const juce::var& project)
{
    std::set<juce::String> names;
    collect (project, names);
    return names;
}

bool isUsed (const std::set<juce::String>& names, const juce::File& file)
{
    return names.count (file.getFileName().toLowerCase()) > 0;
}

int countRecordings (const juce::File& bundle, const juce::var& project)
{
    const auto names = namesIn (project);
    int count = 0;
    for (const auto& file : bundle.getChildFile ("audio").findChildFiles (juce::File::findFiles, false))
    {
        const auto name = file.getFileNameWithoutExtension();
        const auto at = name.lastIndexOf (" Take ");
        if (at >= 0 && juce::CharacterFunctions::isDigit (name[at + 6]) && isUsed (names, file))
            ++count;
    }
    return count;
}

Found find (const juce::File& bundle, const juce::var& project)
{
    Found found;
    auto now = namesIn (project);
    now.merge (namesIn (juce::JSON::parse (bundle.getChildFile ("project.json"))));

    std::vector<juce::File> left;
    for (const auto& file : bundle.getChildFile ("audio").findChildFiles (juce::File::findFiles, true, "*", juce::File::FollowSymlinks::no))
        if (! isUsed (now, file))
            left.push_back (file);
    if (left.empty())
        return found;

    std::set<juce::String> before;
    for (const auto& version : songversions::list (bundle))
    {
        juce::var json;
        if (songversions::read (bundle, version.id, json).failed())
            continue;
        const auto names = namesIn (json);
        if (std::any_of (left.begin(), left.end(), [&] (const juce::File& f) { return isUsed (names, f); }))
        {
            found.versions.add (version.id);
            before.insert (names.begin(), names.end());
        }
    }

    for (const auto& file : left)
        (isUsed (before, file) ? found.onlyInVersions : found.unused).push_back (file);
    return found;
}

} // namespace label::unusedaudio
