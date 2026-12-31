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

std::optional<juce::int64> bytesFree (const juce::File& target)
{
    auto folder = target;
    while (! folder.isDirectory() && folder.getParentDirectory() != folder)
        folder = folder.getParentDirectory();

    if (! folder.isDirectory() || folder.getVolumeTotalSize() <= 0)
        return {};

    return folder.getBytesFreeOnVolume();
}

juce::String roomProblem (const juce::File& target, double seconds, double sampleRate)
{
    constexpr double leftForSaving = 100.0 * 1024 * 1024;
    const auto needed = juce::jmax (0.0, seconds) * sampleRate * 2.0 * sizeof (float) + leftForSaving;
    const auto left = bytesFree (target);

    if (! left.has_value() || (double) *left >= needed)
        return {};

    const auto megabytes = [] (double bytes) { return juce::String (juce::roundToInt (juce::jmin (bytes / (1024.0 * 1024.0), 1.0e9))) + " MB"; };
    return "There isn't enough room on the disk: this needs " + megabytes (needed) + ", and " + megabytes ((double) *left) + " are free.";
}

juce::String likelyReason (const juce::File& target, juce::int64 needed)
{
    if (const auto left = bytesFree (target); left.has_value() && *left < juce::jmax ((juce::int64) 20 * 1024 * 1024, needed))
        return "The disk is full.";

   #if JUCE_WINDOWS
    return LABEL_PRODUCT_NAME " may not be allowed to write there: choose another folder, or allow " LABEL_PRODUCT_NAME
           " in Windows Security (Controlled folder access).";
   #else
    return LABEL_PRODUCT_NAME " may not be allowed to write there: choose another folder.";
   #endif
}

} // namespace label::safewrite
