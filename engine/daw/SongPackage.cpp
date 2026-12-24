#include "daw/SongPackage.h"

#include "daw/StoredZip.h"

namespace label::songpackage
{

namespace
{
    constexpr auto projectFile = "project.json";
    const char* const folders[] { "audio", "freeze", "pitch" };

    juce::File ownCopy (const juce::File& f)    { return juce::File (juce::String::fromUTF8 (f.getFullPathName().toRawUTF8())); }

    juce::String noteFor (const Package& p)
    {
        const juce::String line = "\r\n";
        auto text = p.name + line + line
                  + "A song made with " LABEL_PRODUCT_NAME ". To open it, choose File > Open Song from ZIP in " LABEL_PRODUCT_NAME "," + line
                  + "or drop the ZIP on its window." + line;
        const auto list = [&] (const char* title, const juce::StringArray& names)
        {
            if (names.isEmpty())
                return;
            text += line + title + line;
            for (const auto& n : names)
                text += "- " + n + line;
        };
        list ("It sings with these voices, which aren't in this file:", p.voices);
        list ("It uses these plugins, which aren't in this file:", p.plugins);
        return text;
    }

    /** Where the song is in a ZIP: the path before "project.json" ("" or "My Song.label/"). */
    std::optional<juce::String> songIn (const juce::ZipFile& zip)
    {
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto path = zip.getEntry (i)->filename.replaceCharacter ('\\', '/');
            if (path == projectFile || (path.endsWith (juce::String ("/") + projectFile) && path.indexOfChar ('/') == path.lastIndexOfChar ('/')))
                return path.dropLastCharacters ((int) std::strlen (projectFile));
        }
        return {};
    }

    /** Whether a file can have this name on every system. */
    bool isPlainName (const juce::String& name)
    {
        for (auto c : name)
            if (c < 32 || juce::String ("<>:\"|?*\\/").containsChar (c))
                return false;
        return name.isNotEmpty() && ! name.endsWithChar ('.') && ! name.endsWithChar (' '); // "." and ".." too
    }

    /** A name for the song's folder, without what a file's can't have. */
    juce::String folderNameFor (const juce::String& name)
    {
        const auto plain = name.removeCharacters ("<>:\"|?*\\/").trimCharactersAtEnd (". ").trim();
        return isPlainName (plain) ? plain : juce::String ("Song");
    }

    /** One of the files a song has, by its path in the song's folder. */
    bool belongs (const juce::String& path)
    {
        if (path == projectFile)
            return true;

        const auto parts = juce::StringArray::fromTokens (path, "/", {});
        if (parts.size() < 2 || std::none_of (std::begin (folders), std::end (folders), [&] (const char* f) { return parts[0] == f; }))
            return false;
        for (const auto& part : parts)
            if (! isPlainName (part))
                return false;
        return true;
    }
}

std::vector<std::pair<juce::File, juce::String>> filesOf (const juce::File& bundleIn)
{
    std::vector<std::pair<juce::File, juce::String>> files;
    const auto bundle = ownCopy (bundleIn);
    for (const auto* folder : folders)
        for (const auto& file : bundle.getChildFile (folder).findChildFiles (juce::File::findFiles, true, "*", juce::File::FollowSymlinks::no))
            files.emplace_back (ownCopy (file), file.getRelativePathFrom (bundle).replaceCharacter ('\\', '/'));
    std::sort (files.begin(), files.end(), [] (const auto& a, const auto& b) { return a.second < b.second; });
    return files;
}

juce::Result write (const Package& package, const juce::File& target, const std::function<bool()>& stop)
{
    juce::TemporaryFile temporary (target);
    {
        juce::FileOutputStream out (temporary.getFile());
        if (out.failedToOpen())
            return juce::Result::fail ("Couldn't write " + target.getFullPathName() + ". Choose another folder.");

        const auto couldnt = [&]
        {
            if (stop != nullptr && stop())
                return juce::Result::fail ("Stopped.");
            return juce::Result::fail ("Couldn't write " + target.getFullPathName() + ". Is the disk full, or the song's audio over 4 GB?");
        };

        StoredZip zip (out);
        const auto root = folderNameFor (package.name) + "." LABEL_PROJECT_EXTENSION "/";
        for (const auto& [name, text] : { std::pair { juce::String ("About this song.txt"), noteFor (package) }, std::pair { root + projectFile, package.json } })
        {
            juce::MemoryInputStream in (text.toRawUTF8(), text.getNumBytesAsUTF8(), false);
            if (! zip.add (in, name, stop))
                return couldnt();
        }

        for (const auto& [file, path] : package.files)
        {
            juce::FileInputStream in (file);
            if (in.failedToOpen())
                return juce::Result::fail (file.getFileName() + " can't be read.");
            if (! zip.add (in, root + path, stop))
                return couldnt();
        }

        if (! zip.finish())
            return couldnt();
    }
    if (! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Couldn't replace " + target.getFullPathName() + ". Is it open in another program?");
    return juce::Result::ok();
}

bool isPackage (const juce::File& file)
{
    return file.hasFileExtension ("zip") && file.existsAsFile() && songIn (juce::ZipFile (file)).has_value();
}

juce::Result unpack (const juce::File& file, const juce::File& parent, juce::File& bundle, const std::function<bool()>& stop)
{
    juce::ZipFile zip (file);
    const auto root = songIn (zip);
    if (! root.has_value())
        return juce::Result::fail (file.getFileName() + " has no " LABEL_PRODUCT_NAME " song in it.");

    juce::int64 bytes = 0;
    for (int i = 0; i < zip.getNumEntries(); ++i)
        bytes += juce::jmax ((juce::int64) 0, zip.getEntry (i)->uncompressedSize);
    if (bytes > parent.getBytesFreeOnVolume())
        return juce::Result::fail ("There isn't room for the song in " + parent.getFullPathName() + ".");

    auto name = root->isEmpty() ? file.getFileNameWithoutExtension() : root->dropLastCharacters (1);
    if (name.endsWithIgnoreCase ("." LABEL_PROJECT_EXTENSION))
        name = name.dropLastCharacters ((int) std::strlen ("." LABEL_PROJECT_EXTENSION));

    const auto target = parent.getNonexistentChildFile (folderNameFor (name), "." LABEL_PROJECT_EXTENSION, true);
    if (! target.createDirectory())
        return juce::Result::fail ("Couldn't create " + target.getFullPathName() + ".");

    // Its files are closed by the time this returns: Windows can't delete an open one.
    const auto write = [&]
    {
        const auto damaged = juce::Result::fail (file.getFileName() + " can't be unpacked. It may be damaged: ask for it again.");
        juce::HeapBlock<char> block (1 << 16);
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto whole = zip.getEntry (i)->filename.replaceCharacter ('\\', '/');
            const auto path = whole.substring (root->length());
            if (! whole.startsWith (*root) || ! belongs (path))
                continue;

            const auto to = target.getChildFile (path);
            const std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            if (in == nullptr || ! to.isAChildOf (target) || ! to.getParentDirectory().createDirectory())
                return damaged;

            juce::FileOutputStream out (to);
            const auto couldnt = juce::Result::fail ("Couldn't write " + to.getFullPathName() + ". Is the disk full?");
            if (out.failedToOpen())
                return couldnt;
            for (juce::int64 left = zip.getEntry (i)->uncompressedSize; left > 0;)
            {
                if (stop != nullptr && stop())
                    return juce::Result::fail ("Stopped.");
                const auto got = in->read (block, (int) juce::jmin (left, (juce::int64) (1 << 16)));
                if (got <= 0)
                    return damaged;
                if (! out.write (block, (size_t) got))
                    return couldnt;
                left -= got;
            }
            out.flush();
            if (out.getStatus().failed())
                return couldnt;
        }
        return juce::Result::ok();
    };

    if (const auto result = write(); result.failed())
    {
        target.deleteRecursively();
        return result;
    }

    bundle = target;
    return juce::Result::ok();
}

} // namespace label::songpackage
