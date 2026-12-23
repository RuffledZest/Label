#include "daw/FlacTags.h"

#include <vector>

// The format: RFC 9639. A file is "fLaC", then metadata blocks (a byte with the last-block flag and
// the type, a 24-bit big-endian length, the content), then the audio.
namespace label::flactags
{

namespace
{
    constexpr int commentType = 4;

    struct Block
    {
        int type = 0;
        juce::MemoryBlock content;
    };

    /** The blocks before the audio, leaving the stream at its first byte. False if it isn't FLAC. */
    bool readBlocks (juce::InputStream& in, std::vector<Block>& blocks)
    {
        char magic[4] {};
        if (in.read (magic, 4) != 4 || std::memcmp (magic, "fLaC", 4) != 0)
            return false;

        for (bool last = false; ! last;)
        {
            juce::uint8 header[4] {};
            if (in.read (header, 4) != 4)
                return false;

            last = (header[0] & 0x80) != 0;
            const auto length = (header[1] << 16) | (header[2] << 8) | header[3];
            Block block;
            block.type = header[0] & 0x7f;
            if (length > in.getNumBytesRemaining()
                || (length > 0 && in.readIntoMemoryBlock (block.content, length) != (size_t) length))
                return false;
            blocks.push_back (std::move (block));
        }

        return true;
    }

    void writeText (juce::OutputStream& out, const juce::String& text)
    {
        out.writeInt ((int) text.getNumBytesAsUTF8()); // little-endian, as the comment block alone is
        out.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
    }
}

bool write (const juce::File& file, const juce::StringPairArray& tags)
{
    if (tags.size() == 0)
        return true;

    juce::MemoryOutputStream comment;
    writeText (comment, "Label");
    comment.writeInt (tags.size());
    for (const auto& key : tags.getAllKeys())
        writeText (comment, key + "=" + tags[key]);

    if (comment.getDataSize() > 0xffffff)
        return false;

    juce::TemporaryFile temp (file);
    {
        juce::FileInputStream in (file);
        std::vector<Block> blocks;
        if (in.failedToOpen() || ! readBlocks (in, blocks))
            return false;

        std::erase_if (blocks, [] (const Block& b) { return b.type == commentType; });
        blocks.push_back ({ commentType, comment.getMemoryBlock() });

        juce::FileOutputStream out (temp.getFile());
        if (out.failedToOpen())
            return false;

        out.write ("fLaC", 4);
        for (const auto& block : blocks)
        {
            const auto size = block.content.getSize();
            out.writeByte ((char) (block.type | (&block == &blocks.back() ? 0x80 : 0)));
            out.writeByte ((char) (size >> 16));
            out.writeByte ((char) (size >> 8));
            out.writeByte ((char) size);
            out.write (block.content.getData(), size);
        }

        const auto audio = in.getNumBytesRemaining();
        if (out.writeFromInputStream (in, -1) != audio)
            return false;

        out.flush();
        if (out.getStatus().failed())
            return false;
    }

    return temp.overwriteTargetFileWithTemporary();
}

juce::StringPairArray read (const juce::File& file)
{
    juce::StringPairArray tags;
    juce::FileInputStream in (file);
    std::vector<Block> blocks;
    if (in.failedToOpen() || ! readBlocks (in, blocks))
        return tags;

    for (const auto& block : blocks)
    {
        if (block.type != commentType)
            continue;

        juce::MemoryInputStream content (block.content, false);
        const auto text = [&]
        {
            juce::MemoryBlock bytes;
            const auto length = content.readInt();
            if (length > 0 && length <= content.getNumBytesRemaining())
                content.readIntoMemoryBlock (bytes, length);
            return bytes.toString();
        };

        text(); // who wrote it
        for (auto left = content.readInt(); left > 0 && ! content.isExhausted(); --left)
        {
            const auto entry = text();
            tags.set (entry.upToFirstOccurrenceOf ("=", false, false), entry.fromFirstOccurrenceOf ("=", false, false));
        }
    }

    return tags;
}

} // namespace label::flactags
