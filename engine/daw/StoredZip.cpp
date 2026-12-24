#include "daw/StoredZip.h"

#include <array>

namespace label
{

namespace
{
    /** The checksum ZIP files use (CRC-32), over what came before (`crc`) and this. */
    juce::uint32 checksum (juce::uint32 crc, const juce::uint8* data, size_t size)
    {
        static const auto table = []
        {
            std::array<juce::uint32, 256> t {};
            for (juce::uint32 i = 0; i < 256; ++i)
            {
                auto c = i;
                for (int bit = 0; bit < 8; ++bit)
                    c = (c & 1) != 0 ? 0xedb88320u ^ (c >> 1) : c >> 1;
                t[i] = c;
            }
            return t;
        }();

        crc = ~crc;
        for (size_t i = 0; i < size; ++i)
            crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
        return ~crc;
    }

    const juce::String& ascii()
    {
        static const auto all = [] { juce::String s; for (char c = 32; c < 127; ++c) s += c; return s; }();
        return all;
    }
}

void StoredZip::writeFields (const Entry& e)
{
    out.writeShort (10);                // version needed: 1.0
    out.writeShort (e.name.containsOnly (ascii()) ? 0 : 1 << 11); // the name is in UTF-8
    out.writeShort (0);                 // stored
    out.writeShort (0);                 // midnight,
    out.writeShort ((1 << 5) | 1);      // 1 Jan 1980 (no date)
    out.writeInt ((int) e.crc);
    out.writeInt ((int) e.size);
    out.writeInt ((int) e.size);
    out.writeShort ((short) e.name.getNumBytesAsUTF8());
    out.writeShort (0);                 // no extra field
}

bool StoredZip::add (juce::InputStream& in, const juce::String& name, const std::function<bool()>& stop)
{
    Entry entry { name, 0, 0, (juce::uint32) out.getPosition() };
    const auto header = [&]
    {
        out.writeInt (0x04034b50);
        writeFields (entry);
        return out.write (name.toRawUTF8(), name.getNumBytesAsUTF8());
    };
    if (out.getPosition() + in.getNumBytesRemaining() > mostBytes || ! header())
        return false;

    juce::HeapBlock<juce::uint8> block (1 << 16);
    juce::int64 size = 0;
    for (;;)
    {
        if (stop != nullptr && stop())
            return false;
        const auto got = in.read (block, 1 << 16);
        if (got < 0)
            return false;
        if (got == 0)
            break;
        entry.crc = checksum (entry.crc, block, (size_t) got);
        size += got;
        if (out.getPosition() + got > mostBytes || ! out.write (block, (size_t) got))
            return false;
    }

    // The header again, now that the size and checksum are known.
    entry.size = (juce::uint32) size;
    const auto end = out.getPosition();
    if (! out.setPosition (entry.at) || ! header() || ! out.setPosition (end))
        return false;
    entries.push_back (entry);
    return true;
}

bool StoredZip::finish()
{
    const auto start = out.getPosition();
    for (const auto& e : entries)
    {
        out.writeInt (0x02014b50);
        out.writeShort (20);            // made by version 2.0
        writeFields (e);
        out.writeShort (0);             // no comment
        out.writeShort (0);             // on disk 0
        out.writeShort (0);             // attributes
        out.writeInt (0);
        out.writeInt ((int) e.at);
        out.write (e.name.toRawUTF8(), e.name.getNumBytesAsUTF8());
    }
    const auto end = out.getPosition();
    if (end > mostBytes)
        return false;

    out.writeInt (0x06054b50);
    out.writeInt (0);                   // one disk
    out.writeShort ((short) entries.size());
    out.writeShort ((short) entries.size());
    out.writeInt ((int) (end - start));
    out.writeInt ((int) (juce::uint32) start);
    out.writeShort (0);                 // no comment
    out.flush();
    return out.getStatus().wasOk();
}

} // namespace label
