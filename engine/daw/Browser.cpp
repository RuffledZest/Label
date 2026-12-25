#include "daw/Browser.h"

#include "daw/DawProjectImport.h"
#include "daw/Recording.h"
#include "vocal/core/ScoreImport.h"

#include <algorithm>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace label::browser
{

const char* nameOf (Kind kind)
{
    switch (kind)
    {
        case Kind::score: return "score";
        case Kind::song:  return "song";
        case Kind::audio: break;
    }
    return "audio";
}

Listing list (const juce::File& folder, const std::function<bool (const juce::File&)>& isAudio, const std::function<bool()>& stop)
{
    Listing listing;

    if (! folder.isDirectory())
        return listing;

    listing.found = true;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
    {
        if (stop && stop())
            break;

        const auto file = entry.getFile();

        // Dot files are hidden on macOS and Linux; the iterator leaves them out only there.
        if (file.getFileName().startsWithChar ('.'))
            continue;

        if ((int) (listing.folders.size() + listing.files.size()) >= most)
        {
            listing.truncated = true;
            break;
        }

        if (entry.isDirectory())
        {
            if (file.hasFileExtension (LABEL_PROJECT_EXTENSION))
                listing.files.push_back ({ file.getFileNameWithoutExtension(), file.getFullPathName(), Kind::song, 0 });
            else
                listing.folders.push_back ({ file.getFileName(), file.getFullPathName(), Kind::audio, 0 });
        }
        else if (vocal::isSongFile (file) || dawproject::isFile (file))
            listing.files.push_back ({ file.getFileName(), file.getFullPathName(), Kind::score, entry.getFileSize() });
        else if (isAudio (file))
            listing.files.push_back ({ file.getFileName(), file.getFullPathName(), Kind::audio, entry.getFileSize() });
    }

    const auto byName = [] (const Item& a, const Item& b) { return a.name.compareNatural (b.name) < 0; };
    std::sort (listing.folders.begin(), listing.folders.end(), byName);
    std::sort (listing.files.begin(), listing.files.end(), byName);
    return listing;
}

namespace
{
    /** Whether a file is only a name here and its contents are fetched when read (OneDrive's
        "online-only"). */
    bool onlyInCloud ([[maybe_unused]] const juce::File& file)
    {
       #if JUCE_WINDOWS
        const auto found = GetFileAttributesW (file.getFullPathName().toWideCharPointer());
        constexpr DWORD recallOnOpen = 0x00040000, recallOnRead = 0x00400000; // in newer Windows headers only
        return found != INVALID_FILE_ATTRIBUTES && (found & (FILE_ATTRIBUTE_OFFLINE | recallOnOpen | recallOnRead)) != 0;
       #else
        return false;
       #endif
    }
}

double lengthOf (const juce::File& file, juce::AudioFormatManager& formats)
{
    if (! file.existsAsFile() || onlyInCloud (file) || recording::isCutOff (file)) // JUCE's reader can crash on one cut off
        return 0;

    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    return reader != nullptr && reader->sampleRate > 0 && reader->lengthInSamples > 0 ? (double) reader->lengthInSamples / reader->sampleRate : 0;
}

std::vector<Place> places (const juce::StringArray& added)
{
    std::vector<Place> result;

    const auto add = [&] (const juce::File& folder, bool byUser)
    {
        const auto path = folder.getFullPathName();
        const auto same = [&] (const Place& p) { return juce::File (p.path) == folder; };

        if (std::none_of (result.begin(), result.end(), same))
            result.push_back ({ folder.getFileName().isNotEmpty() ? folder.getFileName() : path, path, byUser });
    };

    using File = juce::File;

    for (const auto& folder : { File::getSpecialLocation (File::userMusicDirectory), File::getSpecialLocation (File::userDocumentsDirectory),
                                File::getSpecialLocation (File::userDesktopDirectory), File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads") })
        if (folder.isDirectory())
            add (folder, false);

    for (const auto& path : added)
        if (File::isAbsolutePath (path))
            add (File (path), true);

    return result;
}

} // namespace label::browser
