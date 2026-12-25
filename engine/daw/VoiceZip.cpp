#include "daw/VoiceZip.h"

#include "daw/Unzip.h"
#include "vocal/utau/TextEncoding.h"

namespace label::voicezip
{

namespace
{
    struct Entry
    {
        juce::String path;
        bool locked = false; // with a password
        int method = 0;      // 0: stored, 8: deflated; JUCE reads no others
    };

    /** A Unicode copy of the name some programs add beside the old one (Info-ZIP's 0x7075). */
    juce::String unicodeName (const juce::uint8* extra, size_t size)
    {
        while (size >= 4)
        {
            const auto id = juce::ByteOrder::littleEndianShort (extra);
            const auto length = (size_t) juce::ByteOrder::littleEndianShort (extra + 2);
            if (length + 4 > size)
                break;
            if (id == 0x7075 && length > 5 && extra[4] == 1)
                return juce::String::fromUTF8 (reinterpret_cast<const char*> (extra) + 9, (int) length - 5);
            extra += length + 4;
            size -= length + 4;
        }
        return {};
    }

    /** The ZIP's list of files, with their names read right (juce::ZipFile takes all for UTF-8), in the
        order juce::ZipFile has them. Empty if it isn't a ZIP. */
    std::vector<Entry> entriesOf (const juce::File& file)
    {
        juce::FileInputStream in (file);
        if (in.failedToOpen())
            return {};

        // The end record: in the last 64 KB, as a comment can follow it.
        const auto length = in.getTotalLength();
        const auto tail = juce::jmin (length, (juce::int64) (22 + 0xffff));
        juce::MemoryBlock block;
        in.setPosition (length - tail);
        in.readIntoMemoryBlock (block, (juce::pointer_sized_int) tail);
        const auto* bytes = static_cast<const juce::uint8*> (block.getData());

        auto at = (int) block.getSize() - 22;
        while (at >= 0 && juce::ByteOrder::littleEndianInt (bytes + at) != 0x06054b50)
            --at;
        if (at < 0)
            return {};

        const auto count = (int) juce::ByteOrder::littleEndianShort (bytes + at + 10);
        const auto listSize = (juce::int64) juce::ByteOrder::littleEndianInt (bytes + at + 12);
        const auto listAt = (juce::int64) juce::ByteOrder::littleEndianInt (bytes + at + 16);
        if (listAt + listSize > length)
            return {};

        juce::MemoryBlock list;
        in.setPosition (listAt);
        in.readIntoMemoryBlock (list, (juce::pointer_sized_int) listSize);

        struct Raw { const char* name; int length; bool utf8; };
        std::vector<Raw> raw;
        std::vector<Entry> entries;
        juce::MemoryOutputStream unsaid; // every name that doesn't say how it's written
        const auto* p = static_cast<const juce::uint8*> (list.getData());
        for (auto left = list.getSize(); (int) entries.size() < count && left >= 46 && juce::ByteOrder::littleEndianInt (p) == 0x02014b50;)
        {
            const auto flags = juce::ByteOrder::littleEndianShort (p + 8);
            const auto nameLength = (size_t) juce::ByteOrder::littleEndianShort (p + 28);
            const auto extraLength = (size_t) juce::ByteOrder::littleEndianShort (p + 30);
            const auto size = 46 + nameLength + extraLength + (size_t) juce::ByteOrder::littleEndianShort (p + 32);
            if (size > left)
                break;

            Entry e;
            e.locked = (flags & 1) != 0;
            e.method = juce::ByteOrder::littleEndianShort (p + 10);
            e.path = unicodeName (p + 46 + nameLength, extraLength);
            const Raw r { reinterpret_cast<const char*> (p) + 46, (int) nameLength, (flags & (1 << 11)) != 0 };
            if (! r.utf8)
                unsaid.write (r.name, nameLength);
            raw.push_back (r);
            entries.push_back (e);
            p += size;
            left -= size;
        }

        // All of them together: a single short Shift-JIS name can look like UTF-8.
        const auto allUtf8 = unsaid.getDataSize() == 0
                          || juce::CharPointer_UTF8::isValidString (static_cast<const char*> (unsaid.getData()), (int) unsaid.getDataSize());
        for (size_t i = 0; i < entries.size(); ++i)
        {
            auto& path = entries[i].path;
            if (path.isEmpty())
                path = raw[i].utf8 || allUtf8 ? juce::String::fromUTF8 (raw[i].name, raw[i].length)
                                              : vocal::decodeShiftJis (raw[i].name, (size_t) raw[i].length);
            path = vocal::joinKanaMarks (path.replaceCharacter ('\\', '/'));
        }
        return entries;
    }

    juce::String nameOf (const juce::String& path)      { return path.fromLastOccurrenceOf ("/", false, false); }
    juce::String folderOf (const juce::String& path)    { return path.upToLastOccurrenceOf ("/", false, false); }

    bool isVoiceFile (const juce::String& path)
    {
        const auto name = nameOf (path);
        return ! path.startsWithIgnoreCase ("__MACOSX/") && (name.equalsIgnoreCase ("oto.ini") || name.equalsIgnoreCase ("dsconfig.yaml"));
    }

    /** What a voice doesn't need: folders' own entries, a Mac's hidden files, and programs (some old
        voices bring a resampler or an installer). */
    bool isWanted (const juce::String& path)
    {
        const auto name = nameOf (path);
        if (name.isEmpty() || path.startsWithIgnoreCase ("__MACOSX/") || name.startsWith ("._") || name == ".DS_Store")
            return false;
        for (const auto* program : { "exe", "dll", "com", "scr", "msi", "bat", "cmd", "ps1", "vbs", "js", "jar", "lnk", "url", "reg", "hta", "app", "sh", "command" })
            if (name.endsWithIgnoreCase (juce::String (".") + program))
                return false;
        return unzip::isPlainPath (path);
    }

    /** The folder every path is in ("" for the top). */
    juce::String commonFolder (const juce::StringArray& paths)
    {
        auto folder = paths.isEmpty() ? juce::String() : folderOf (paths[0]);
        for (const auto& p : paths)
            while (folder.isNotEmpty() && ! p.startsWith (folder + "/"))
                folder = folder.containsChar ('/') ? folderOf (folder) : juce::String();
        return folder;
    }

    /** Where the voice is among the ZIP's files. A DiffSinger voice's own dsconfig.yaml is the outermost
        one (its models have theirs); a UTAU voicebank can have an oto.ini for each pitch, below its
        character.txt. */
    juce::String voiceFolderIn (const juce::StringArray& paths)
    {
        juce::StringArray otos;
        juce::String outermost;
        auto depth = std::numeric_limits<int>::max();
        for (const auto& p : paths)
        {
            const auto levels = juce::StringArray::fromTokens (p, "/", {}).size();
            if (nameOf (p).equalsIgnoreCase ("oto.ini"))
                otos.add (p);
            else if (nameOf (p).equalsIgnoreCase ("dsconfig.yaml") && levels < depth)
            {
                depth = levels;
                outermost = p;
            }
        }
        if (outermost.isNotEmpty())
            return folderOf (outermost);

        const auto common = commonFolder (otos);
        for (const auto& p : paths) // one pitch in a folder below: its character.txt names the voice
            if (nameOf (p).equalsIgnoreCase ("character.txt") && common.startsWith (folderOf (p)) && otos.size() == 1)
                return folderOf (p);
        return common;
    }

    /** Unpacked here before: every file, the same size. */
    bool hasAll (const juce::File& folder, const juce::ZipFile& zip, const std::vector<unzip::Item>& items)
    {
        return folder.isDirectory() && std::all_of (items.begin(), items.end(), [&] (const unzip::Item& item)
        {
            const auto file = folder.getChildFile (item.path);
            return file.existsAsFile() && file.getSize() == zip.getEntry (item.entry)->uncompressedSize;
        });
    }
}

bool isVoice (const juce::File& file)
{
    if (! file.hasFileExtension ("zip") || ! file.existsAsFile())
        return false;
    const auto entries = entriesOf (file);
    return std::any_of (entries.begin(), entries.end(), [] (const Entry& e) { return isVoiceFile (e.path); });
}

bool isVoiceFolder (const juce::File& folder)
{
    const auto has = [] (const juce::File& f) { return f.getChildFile ("oto.ini").existsAsFile() || f.getChildFile ("dsconfig.yaml").existsAsFile(); };
    if (! folder.isDirectory())
        return false;
    const auto inside = folder.findChildFiles (juce::File::findDirectories, false);
    return has (folder) || std::any_of (inside.begin(), inside.end(), has);
}

juce::File defaultFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (LABEL_PRODUCT_NAME " Voices");
}

juce::Result install (const juce::File& file, const juce::File& parent, juce::File& voice, const std::function<bool()>& stop)
{
    const auto entries = entriesOf (file);
    juce::ZipFile zip (file);
    juce::StringArray paths;
    std::vector<unzip::Item> items;
    for (int i = 0; i < (int) entries.size(); ++i)
        if (isWanted (entries[(size_t) i].path))
        {
            paths.add (entries[(size_t) i].path);
            items.push_back ({ i, entries[(size_t) i].path });
        }

    if ((int) entries.size() != zip.getNumEntries() || std::none_of (paths.begin(), paths.end(), isVoiceFile))
        return juce::Result::fail (file.getFileName() + " has no voice in it: a UTAU voicebank has an oto.ini, a DiffSinger voice a dsconfig.yaml.");
    for (const auto& item : items)
    {
        const auto& e = entries[(size_t) item.entry];
        if (e.locked)
            return juce::Result::fail (file.getFileName() + " has a password. Unpack it yourself, then choose the voice's folder.");
        if (e.method != 0 && e.method != 8)
            return juce::Result::fail (file.getFileName() + " is packed in a way Label can't read. Unpack it yourself, then choose the voice's folder.");
    }

    // One folder with everything gives its name; else the ZIP's.
    auto name = file.getFileNameWithoutExtension();
    auto inside = voiceFolderIn (paths);
    if (const auto top = commonFolder (paths).upToFirstOccurrenceOf ("/", false, false); top.isNotEmpty())
    {
        name = top;
        inside = inside.substring (top.length() + 1);
        for (auto& item : items)
            item.path = item.path.substring (top.length() + 1);
    }
    name = unzip::folderNameFor (name, "Voice");

    if (! parent.createDirectory())
        return juce::Result::fail ("Couldn't create " + parent.getFullPathName() + ".");
    auto target = parent.getChildFile (name);
    if (! hasAll (target, zip, items))
    {
        target = parent.getNonexistentChildFile (name, {}, true);
        if (const auto result = unzip::into (zip, items, target, file.getFileName(), stop); result.failed())
            return result;
    }
    voice = inside.isEmpty() ? target : target.getChildFile (inside);
    return juce::Result::ok();
}

} // namespace label::voicezip
