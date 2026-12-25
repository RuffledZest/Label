#include "vocal/core/VoicePicture.h"

#include "vocal/utau/TextEncoding.h"

namespace label::vocal
{

namespace
{
    constexpr int maxBytes = 4 * 1024 * 1024;

    juce::String valueOf (const juce::String& text, const juce::String& key, juce::juce_wchar separator)
    {
        for (const auto& line : juce::StringArray::fromLines (text))
            if (line.upToFirstOccurrenceOf (juce::String::charToString (separator), false, false).trim().equalsIgnoreCase (key))
                return line.fromFirstOccurrenceOf (juce::String::charToString (separator), false, false).trim().unquoted();
        return {};
    }

    /** What the bytes are, whatever the file is called. */
    const char* mimeOf (const juce::MemoryBlock& data)
    {
        const auto starts = [&] (const char* with, size_t size, size_t at = 0)
        {
            return data.getSize() >= at + size && std::memcmp (static_cast<const char*> (data.getData()) + at, with, size) == 0;
        };
        if (starts ("\x89PNG", 4))      return "image/png";
        if (starts ("\xff\xd8\xff", 3)) return "image/jpeg";
        if (starts ("GIF8", 4))         return "image/gif";
        if (starts ("BM", 2))           return "image/bmp";
        if (starts ("RIFF", 4) && starts ("WEBP", 4, 8)) return "image/webp";
        return nullptr;
    }
}

juce::File findVoicePicture (const juce::File& folder)
{
    const auto yaml = readVoicebankText (folder.getChildFile ("character.yaml"));
    const auto txt = readVoicebankText (folder.getChildFile ("character.txt"));

    for (const auto& name : { valueOf (yaml, "image", ':'), valueOf (txt, "image", '='), valueOf (yaml, "portrait", ':'),
                              juce::String ("icon.png"), juce::String ("icon.jpg"), juce::String ("icon.bmp") })
    {
        if (name.isEmpty() || juce::File::isAbsolutePath (name))
            continue;
        const auto file = folder.getChildFile (name.replaceCharacter ('\\', '/'));
        if (file.isAChildOf (folder) && file.existsAsFile())
            return file;
    }
    return {};
}

juce::String voicePictureUrl (const juce::File& folder)
{
    const auto file = findVoicePicture (folder);
    juce::MemoryBlock data;
    if (file == juce::File() || file.getSize() > maxBytes || ! file.loadFileAsData (data))
        return {};
    const auto* mime = mimeOf (data);
    return mime == nullptr ? juce::String() : "data:" + juce::String (mime) + ";base64," + juce::Base64::toBase64 (data.getData(), data.getSize());
}

} // namespace label::vocal
