#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace label::uilanguage
{
/*  The interface's language: a code the UI knows (ui/src/i18n), kept with the app's settings.

    The end-to-end tests set LABEL_FORGET_PANELS. They read the window's texts in English, whatever
    language the user has it in, and save nothing; with the value "language" (i18n-test) the choice
    is saved, beside the user's own rather than over it. */
inline juce::String settingName()
{
    const auto tests = juce::SystemStats::getEnvironmentVariable ("LABEL_FORGET_PANELS", {});
    return tests.isEmpty() ? "language" : tests == "language" ? "language.tests" : "";
}

inline juce::String get (juce::PropertiesFile& settings)
{
    const auto name = settingName();
    return name.isEmpty() ? juce::String ("en") : settings.getValue (name, "en");
}

/** False if `language` isn't a language code. */
inline bool set (juce::PropertiesFile& settings, const juce::String& language)
{
    if (language.isEmpty() || language.length() > 16 || ! language.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-"))
        return false;

    if (const auto name = settingName(); name.isNotEmpty())
    {
        settings.setValue (name, language);
        settings.saveIfNeeded();
    }

    return true;
}
}
