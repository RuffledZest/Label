#pragma once

#include "daw/AppFolders.h"
#include <tracktion_engine/tracktion_engine.h>

namespace label
{

/** Where Tracktion keeps its own settings (Settings.xml) and temporary files.

    On macOS that is Label's data folder (localDataFolder): Tracktion's default there is
    ~/Library/<name>, the user's Library folder itself rather than its Application Support folder
    where Mac apps keep their data. Elsewhere Tracktion's default, unchanged. The unit tests use
    it too (with their own product name, so they never touch a real user's settings).
*/
struct PropertyStorage final : tracktion::engine::PropertyStorage
{
    PropertyStorage() : tracktion::engine::PropertyStorage (LABEL_PRODUCT_NAME) {}

   #if JUCE_MAC
    juce::File getAppPrefsFolder() override
    {
        const auto folder = localDataFolder();
        folder.createDirectory();
        return folder;
    }
   #endif
};

} // namespace label
