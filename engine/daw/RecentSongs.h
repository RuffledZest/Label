#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace label::recentsongs
{
/*  The songs last opened or saved, newest first, kept with the app's settings (File menu).

    Whether they are still there is only looked at when one is opened: asking about a song on a
    drive that is unplugged or on a network can take seconds. The end-to-end tests
    (LABEL_FORGET_PANELS) keep their own list, not the user's. */
constexpr int maxSongs = 10;

inline juce::String settingName()
{
    return juce::SystemStats::getEnvironmentVariable ("LABEL_FORGET_PANELS", {}).isEmpty() ? "recentSongs" : "recentSongs.tests";
}

/** Full paths of the songs' folders. */
inline juce::StringArray list (juce::PropertiesFile& settings)
{
    juce::StringArray paths;
    const auto saved = juce::JSON::parse (settings.getValue (settingName()));
    if (auto* items = saved.getArray())
        for (const auto& item : *items)
            if (item.isString() && juce::File::isAbsolutePath (item.toString()) && paths.size() < maxSongs)
                paths.add (item.toString());
    return paths;
}

inline void store (juce::PropertiesFile& settings, const juce::StringArray& paths)
{
    juce::Array<juce::var> items;
    for (const auto& path : paths)
        items.add (path);
    settings.setValue (settingName(), juce::JSON::toString (items, true));
}

/** Takes one song out (it was moved or deleted). */
inline void forget (juce::PropertiesFile& settings, const juce::File& song)
{
    auto paths = list (settings);
    paths.removeString (song.getFullPathName(), ! juce::File::areFileNamesCaseSensitive());
    store (settings, paths);
}

/** Puts a song on top; the oldest falls off the end. */
inline void add (juce::PropertiesFile& settings, const juce::File& song)
{
    forget (settings, song);
    auto paths = list (settings);
    paths.insert (0, song.getFullPathName());
    while (paths.size() > maxSongs)
        paths.remove (paths.size() - 1);
    store (settings, paths);
}
}
