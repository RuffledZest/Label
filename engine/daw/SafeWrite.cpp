#include "daw/SafeWrite.h"

namespace label::safewrite
{

namespace
{
    juce::MemoryBlock bytesOf (const juce::String& content)
    {
        juce::MemoryOutputStream out;
        out.writeText (content, false, false, "\r\n");
        return out.getMemoryBlock();
    }
}

bool all (const juce::File& file, const void* bytes, size_t size)
{
    file.deleteFile(); // the stream would add to one that's there

    {
        juce::FileOutputStream out (file);
        if (out.failedToOpen() || (size > 0 && ! out.write (bytes, size)))
            return false;

        out.flush(); // to the disk itself: a power cut after the swap mustn't leave an empty file
        if (out.getStatus().failed())
            return false;
    }

    // The last word: a short write doesn't always set the stream's status.
    return file.getSize() == (juce::int64) size;
}

bool all (const juce::File& file, const juce::String& content)
{
    const auto bytes = bytesOf (content);
    return all (file, bytes.getData(), bytes.getSize());
}

bool data (const juce::File& target, const void* bytes, size_t size)
{
    juce::TemporaryFile temp (target);
    return all (temp.getFile(), bytes, size) && temp.overwriteTargetFileWithTemporary();
}

bool text (const juce::File& target, const juce::String& content)
{
    const auto bytes = bytesOf (content);
    return data (target, bytes.getData(), bytes.getSize());
}

} // namespace label::safewrite
