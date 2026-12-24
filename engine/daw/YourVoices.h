#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace label::yourvoices
{
/*  The voices the user has sung with, the last chosen first, kept with the app's settings: a vocal
    track's voice menu and a clip's offer them, so a voice's folder is looked for once.

    Whether a folder is still there is only looked at when it's chosen, as with the recent songs
    (RecentSongs.h). The end-to-end tests (LABEL_FORGET_PANELS) keep their own list. */
constexpr int maxVoices = 30;

struct Voice
{
    juce::String path, name, kind; // kind: "utau" or "diffsinger"
};

inline juce::String settingName()
{
    return juce::SystemStats::getEnvironmentVariable ("LABEL_FORGET_PANELS", {}).isEmpty() ? "yourVoices" : "yourVoices.tests";
}

inline std::vector<Voice> list (juce::PropertiesFile& settings)
{
    std::vector<Voice> voices;
    const auto saved = juce::JSON::parse (settings.getValue (settingName()));
    if (auto* items = saved.getArray())
        for (const auto& item : *items)
            if (juce::File::isAbsolutePath (item["path"].toString()) && item["name"].toString().isNotEmpty() && (int) voices.size() < maxVoices)
                voices.push_back ({ item["path"].toString(), item["name"].toString(), item["kind"].toString() == "diffsinger" ? "diffsinger" : "utau" });
    return voices;
}

inline juce::var toVar (const std::vector<Voice>& voices)
{
    juce::Array<juce::var> items;
    for (const auto& voice : voices)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("path", voice.path);
        item->setProperty ("name", voice.name);
        item->setProperty ("kind", voice.kind);
        items.add (item);
    }
    return items;
}

inline bool samePath (const juce::String& a, const juce::String& b)
{
    return juce::File::areFileNamesCaseSensitive() ? a == b : a.equalsIgnoreCase (b);
}

inline std::vector<Voice> without (std::vector<Voice> voices, const juce::String& path)
{
    voices.erase (std::remove_if (voices.begin(), voices.end(), [&] (const Voice& v) { return samePath (v.path, path); }), voices.end());
    return voices;
}

/** Takes one out (its folder was moved or deleted). */
inline void forget (juce::PropertiesFile& settings, const juce::File& folder)
{
    settings.setValue (settingName(), juce::JSON::toString (toVar (without (list (settings), folder.getFullPathName())), true));
}

/** Puts one on top; the oldest falls off the end. */
inline void add (juce::PropertiesFile& settings, const Voice& voice)
{
    auto voices = without (list (settings), voice.path);
    voices.insert (voices.begin(), voice);
    if ((int) voices.size() > maxVoices)
        voices.resize ((size_t) maxVoices);
    settings.setValue (settingName(), juce::JSON::toString (toVar (voices), true));
}
}
