#include "daw/Unzip.h"
#include "daw/SafeWrite.h"

namespace label::unzip
{

bool isPlainName (const juce::String& name)
{
    for (auto c : name)
        if (c < 32 || juce::String ("<>:\"|?*\\/").containsChar (c))
            return false;
    return name.isNotEmpty() && ! name.endsWithChar ('.') && ! name.endsWithChar (' ');
}

bool isPlainPath (const juce::String& path)
{
    const auto parts = juce::StringArray::fromTokens (path, "/", {});
    return ! parts.isEmpty() && std::all_of (parts.begin(), parts.end(), isPlainName);
}

juce::String folderNameFor (const juce::String& name, const juce::String& otherwise)
{
    const auto plain = name.removeCharacters ("<>:\"|?*\\/").trimCharactersAtEnd (". ").trim();
    return isPlainName (plain) ? plain : otherwise;
}

juce::Result into (juce::ZipFile& zip, const std::vector<Item>& items, const juce::File& target, const juce::String& zipName, const std::function<bool()>& stop)
{
    juce::int64 bytes = 0;
    for (const auto& item : items)
        bytes += juce::jmax ((juce::int64) 0, zip.getEntry (item.entry)->uncompressedSize);
    if (bytes > target.getParentDirectory().getBytesFreeOnVolume())
        return juce::Result::fail ("There isn't room for it in " + target.getParentDirectory().getFullPathName() + ".");
    if (target.exists() || ! target.createDirectory())
        return juce::Result::fail ("Couldn't create " + target.getFullPathName() + ".");

    // The files are closed by the time this returns: Windows can't delete an open one.
    const auto write = [&]
    {
        const auto damaged = juce::Result::fail (zipName + " can't be unpacked. It may be damaged: get it again.");
        juce::HeapBlock<char> block (1 << 16);
        for (const auto& item : items)
        {
            const auto to = target.getChildFile (item.path);
            const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (item.entry));
            if (in == nullptr || ! isPlainPath (item.path) || ! to.isAChildOf (target) || ! to.getParentDirectory().createDirectory())
                return damaged;

            to.deleteFile(); // twice in the ZIP: the last one counts
            juce::FileOutputStream out (to);
            const auto couldnt = [&] { return juce::Result::fail ("Couldn't write " + to.getFullPathName() + ".\n" + safewrite::likelyReason (to)); };
            if (out.failedToOpen())
                return couldnt();
            for (juce::int64 left = zip.getEntry (item.entry)->uncompressedSize; left > 0;)
            {
                if (stop != nullptr && stop())
                    return juce::Result::fail ("Stopped.");
                const auto got = in->read (block, (int) juce::jmin (left, (juce::int64) (1 << 16)));
                if (got <= 0)
                    return damaged;
                if (! out.write (block, (size_t) got))
                    return couldnt();
                left -= got;
            }
            out.flush();
            if (out.getStatus().failed())
                return couldnt();
        }
        return juce::Result::ok();
    };

    const auto result = write();
    if (result.failed())
        target.deleteRecursively();
    return result;
}

} // namespace label::unzip
