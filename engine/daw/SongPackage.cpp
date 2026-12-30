#include "daw/SongPackage.h"

#include "daw/StoredZip.h"
#include "daw/Unzip.h"
#include "daw/UnusedAudio.h"

namespace label::songpackage
{

namespace
{
    constexpr auto projectFile = "project.json";
    const char* const folders[] { "audio", "freeze", "kept", "pitch" };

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

    /** One of the files a song has, by its path in the song's folder. */
    bool belongs (const juce::String& path)
    {
        if (path == projectFile)
            return true;

        return unzip::isPlainPath (path)
            && std::any_of (std::begin (folders), std::end (folders), [&] (const char* f) { return path.startsWith (juce::String (f) + "/"); });
    }
}

std::vector<std::pair<juce::File, juce::String>> filesOf (const juce::File& bundleIn, const juce::var& project)
{
    std::vector<std::pair<juce::File, juce::String>> files;
    const auto bundle = ownCopy (bundleIn);
    const auto names = unusedaudio::namesIn (project);
    for (const auto* folder : folders)
        for (const auto& file : bundle.getChildFile (folder).findChildFiles (juce::File::findFiles, true, "*", juce::File::FollowSymlinks::no))
            if (unusedaudio::isUsed (names, file) || juce::String (folder) != "audio") // others are looked after by a save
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
        const auto root = unzip::folderNameFor (package.name, "Song") + "." LABEL_PROJECT_EXTENSION "/";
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

    auto name = root->isEmpty() ? file.getFileNameWithoutExtension() : root->dropLastCharacters (1);
    if (name.endsWithIgnoreCase ("." LABEL_PROJECT_EXTENSION))
        name = name.dropLastCharacters ((int) std::strlen ("." LABEL_PROJECT_EXTENSION));

    const auto target = parent.getNonexistentChildFile (unzip::folderNameFor (name, "Song"), "." LABEL_PROJECT_EXTENSION, true);
    std::vector<unzip::Item> items;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto path = zip.getEntry (i)->filename.replaceCharacter ('\\', '/');
        if (path.startsWith (*root) && belongs (path.substring (root->length())))
            items.push_back ({ i, path.substring (root->length()) });
    }

    if (const auto result = unzip::into (zip, items, target, file.getFileName(), stop); result.failed())
        return result;

    bundle = target;
    return juce::Result::ok();
}

} // namespace label::songpackage
