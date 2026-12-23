#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace label::uisize
{
/*  How large everything in the window is drawn, in percent: kept with the app's settings, applied by
    the window (app/MainComponent) with the web view's own zoom, so the page only sees a window with
    more or less room in it.

    The end-to-end tests set LABEL_FORGET_PANELS: they start at 100% whatever the user has, and
    save nothing. */
inline constexpr int smallest = 75, largest = 200;

/** The room the page needs: the smallest the window gets (app/Main.cpp). */
inline constexpr int neededWidth = 960, neededHeight = 600;

inline bool forgotten()
{
    return juce::SystemStats::getEnvironmentVariable ("LABEL_FORGET_PANELS", {}).isNotEmpty();
}

inline int get (juce::PropertiesFile& settings)
{
    return forgotten() ? 100 : juce::jlimit (smallest, largest, settings.getIntValue ("uiSize", 100));
}

inline void set (juce::PropertiesFile& settings, int percent)
{
    if (forgotten())
        return;

    settings.setValue ("uiSize", percent);
    settings.saveIfNeeded();
}

/** The size drawn in a window this large: `chosen`, or as much of it as leaves the page the room it
    needs. Never under 100% for that reason. */
inline int shown (int chosen, int windowWidth, int windowHeight)
{
    const auto most = juce::jmin (windowWidth * 100 / neededWidth, windowHeight * 100 / neededHeight);
    return juce::jmin (chosen, juce::jmax (100, most));
}
}
