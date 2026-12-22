#pragma once

#include <juce_core/juce_core.h>

namespace label
{

/** The name of the app's folders: the product name. Parts of the unit tests run side by side
    (tests/CMakeLists.txt), so there each part has folders of its own. */
inline juce::String appFolderName()
{
   #if LABEL_TEST_PARTS
    if (const auto part = juce::SystemStats::getEnvironmentVariable ("LABEL_TEST_PART", {}); part.isNotEmpty())
        return LABEL_PRODUCT_NAME "-" + part;
   #endif
    return LABEL_PRODUCT_NAME;
}

/** Label's per-machine data folder (untitled songs, recovery, WebView data).

      Windows  %LOCALAPPDATA%\Label
      macOS    ~/Library/Application Support/Label
      Linux    ~/.config/Label

    The folder name is the product name, so the unit-test build (which is
    compiled with a different product name) never touches a real user's data.
*/
inline juce::File localDataFolder()
{
   #if JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation (juce::File::windowsLocalAppData);
   #elif JUCE_MAC
    // JUCE's userApplicationDataDirectory is ~/Library itself on macOS: apps keep their data in
    // its Application Support folder (where Label's Preferences.xml already was).
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
   #else
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #endif

    return base.getChildFile (appFolderName());
}

} // namespace label
