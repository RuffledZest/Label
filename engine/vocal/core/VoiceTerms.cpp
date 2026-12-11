#include "vocal/core/VoiceTerms.h"
#include "vocal/utau/TextEncoding.h"

#include <algorithm>

namespace label::vocal
{

namespace
{
    constexpr juce::int64 maxDocumentBytes = 2 * 1024 * 1024;
    constexpr int maxDocuments = 12;
    constexpr int maxCreditsChars = 4000;

    /** Keywords in a document's name, most important kind first (that's the order shown). */
    const std::vector<std::vector<const char*>>& kinds()
    {
        static const std::vector<std::vector<const char*>> k {
            { "terms", "tos", "eula", "rule", "\xe5\x88\xa9\xe7\x94\xa8\xe8\xa6\x8f\xe7\xb4\x84" /* 利用規約 */,
              "\xe4\xbd\xbf\xe7\x94\xa8\xe8\xa8\xb1\xe8\xab\xbe" /* 使用許諾 */, "\xe8\xa6\x8f\xe7\xb4\x84" /* 規約 */,
              "\xe5\x88\xa9\xe7\x94\xa8\xe6\x9d\xa1\xe4\xbb\xb6" /* 利用条件 */, "\xe3\x81\x94\xe5\x88\xa9\xe7\x94\xa8" /* ご利用 */ },
            { "license", "licence", "copying" },
            { "readme", "read me", "read_me", "read-me", "\xe3\x82\x8a\xe3\x81\xa9\xe3\x81\xbf" /* りどみ */,
              "\xe8\xaa\xad\xe3\x82\x93\xe3\x81\xa7" /* 読んで */, "\xe3\x81\xaf\xe3\x81\x98\xe3\x82\x81\xe3\x81\xab" /* はじめに */,
              "\xe8\xaa\xac\xe6\x98\x8e" /* 説明 */, "\xe6\xb3\xa8\xe6\x84\x8f" /* 注意 */ },
            { "credit" },
            { "notice" },
        };
        return k;
    }

    /** The kind of document a file name is (an index into kinds()), or -1. */
    int kindOf (const juce::String& fileName)
    {
        const auto ext = juce::File::createFileWithoutCheckingPath ("/" + fileName).getFileExtension().toLowerCase();
        if (ext.isNotEmpty() && ext != ".txt" && ext != ".md")
            return -1;

        const auto stem = (ext.isEmpty() ? fileName : fileName.dropLastCharacters (ext.length())).toLowerCase();

        for (int i = 0; i < (int) kinds().size(); ++i)
            for (const auto* word : kinds()[(size_t) i])
            {
                const auto w = juce::String::fromUTF8 (word);
                // "tos" only as the whole name or its start ("photos.txt" isn't terms).
                if (w == "tos" ? (stem == w || stem.startsWith ("tos_") || stem.startsWith ("tos ") || stem.startsWith ("tos-"))
                               : stem.contains (w))
                    return i;
            }

        return -1;
    }

    VoiceDocument readDocument (const juce::File& file)
    {
        VoiceDocument d;
        d.name = file.getFileName();
        d.path = file.getFullPathName();
        d.text = readVoicebankText (file).replace ("\r\n", "\n").replace ("\r", "\n");

        if (d.text.length() > maxDocumentChars)
        {
            d.text = d.text.substring (0, maxDocumentChars);
            d.truncated = true;
        }

        return d;
    }

    /** The documents in a folder and its direct subfolders (but not `skip`), by kind then name. */
    std::vector<VoiceDocument> documentsIn (const juce::File& folder, const juce::File& skip, juce::String& fingerprint)
    {
        struct Found { int kind; int depth; juce::File file; };
        std::vector<Found> found;

        const auto look = [&] (const juce::File& dir, int depth)
        {
            for (const auto& f : dir.findChildFiles (juce::File::findFiles, false))
                if (const auto kind = kindOf (f.getFileName()); kind >= 0 && f.getSize() <= maxDocumentBytes && ! f.isSymbolicLink())
                    found.push_back ({ kind, depth, f });
        };

        look (folder, 0);
        for (const auto& sub : folder.findChildFiles (juce::File::findDirectories, false))
            if (sub != skip && ! sub.isSymbolicLink())
                look (sub, 1);

        std::stable_sort (found.begin(), found.end(), [] (const Found& a, const Found& b)
        {
            if (a.depth != b.depth) return a.depth < b.depth;
            if (a.kind != b.kind) return a.kind < b.kind;
            return a.file.getFileName().compareNatural (b.file.getFileName()) < 0;
        });

        std::vector<VoiceDocument> out;
        for (const auto& f : found)
        {
            if ((int) out.size() >= maxDocuments)
                break;
            fingerprint << f.file.getFileName() << ':' << juce::String (f.file.getSize()) << ':'
                        << juce::String (f.file.getLastModificationTime().toMilliseconds()) << ';';
            out.push_back (readDocument (f.file));
        }

        return out;
    }

    /** "key: value" (character.yaml, vocoder.yaml, dsconfig.yaml) or "key=value" (character.txt). */
    juce::String valueOf (const juce::String& text, const juce::String& key, juce::juce_wchar separator)
    {
        for (const auto& raw : juce::StringArray::fromLines (text))
        {
            const auto line = raw.trimEnd();
            if (! line.startsWith (key))
                continue;

            auto rest = line.substring (key.length()).trimStart();
            if (! rest.startsWithChar (separator))
                continue;

            rest = rest.substring (1).trim();
            if ((rest.startsWithChar ('"') && rest.endsWithChar ('"')) || (rest.startsWithChar ('\'') && rest.endsWithChar ('\'')))
                rest = rest.substring (1, rest.length() - 1);
            return rest;
        }

        return {};
    }

    juce::String textOf (const juce::File& f)
    {
        return f.existsAsFile() && f.getSize() <= maxDocumentBytes ? readVoicebankText (f) : juce::String();
    }

    /** A vocoder folder named in dsconfig.yaml, inside the vocoders folder (no paths). */
    juce::File sharedVocoder (const juce::File& vocodersFolder, const juce::String& name)
    {
        if (name.isEmpty() || vocodersFolder == juce::File() || juce::File::createLegalFileName (name) != name
            || name.containsAnyOf ("/\\") || name == "." || name == "..")
            return {};

        const auto folder = vocodersFolder.getChildFile (name);
        return folder.getChildFile ("vocoder.yaml").existsAsFile() ? folder : juce::File();
    }
}

bool isVoiceDocumentName (const juce::String& fileName)
{
    return kindOf (fileName) >= 0;
}

juce::String nonCommercialLineIn (const juce::String& text)
{
    for (const auto& raw : juce::StringArray::fromLines (text))
    {
        const auto line = raw.trim();
        const auto lower = line.toLowerCase();

        // "commercial and non-commercial use" allows both.
        if (lower.contains ("commercial and non") || lower.contains ("commercial or non")
            || lower.contains ("non-commercial and commercial") || lower.contains ("noncommercial and commercial")
            || lower.contains ("non-commercial or commercial"))
            continue;

        if (lower.contains ("noncommercial") || lower.contains ("non-commercial") || lower.contains ("non commercial")
            || lower.contains ("by-nc") || lower.contains ("by nc") || lower.contains ("cc-nc")
            || line.contains (juce::String::fromUTF8 ("\xe9\x9d\x9e\xe5\x96\xb6\xe5\x88\xa9"))                         // 非営利
            || line.contains (juce::String::fromUTF8 ("\xe5\x95\x86\xe7\x94\xa8\xe5\x88\xa9\xe7\x94\xa8\xe4\xb8\x8d\xe5\x8f\xaf")) // 商用利用不可
            || line.contains (juce::String::fromUTF8 ("\xe5\x95\x86\xe7\x94\xa8\xe4\xb8\x8d\xe5\x8f\xaf")))                 // 商用不可
            return line.length() > 200 ? line.substring (0, 200) + "..." : line;
    }

    return {};
}

VoiceTerms readVoiceTerms (const juce::File& folder, const juce::File& vocodersFolder)
{
    VoiceTerms t;
    t.name = folder.getFileName();

    if (! folder.isDirectory())
        return t;

    const auto characterYaml = textOf (folder.getChildFile ("character.yaml"));
    const auto characterTxt = textOf (folder.getChildFile ("character.txt"));
    const auto dsconfig = textOf (folder.getChildFile ("dsconfig.yaml"));

    const auto pick = [&] (const char* key)
    {
        const auto fromYaml = valueOf (characterYaml, key, ':');
        return fromYaml.isNotEmpty() ? fromYaml : valueOf (characterTxt, key, '=');
    };

    if (const auto n = pick ("name"); n.isNotEmpty())
        t.name = n;
    t.author = pick ("author");
    t.web = pick ("web");
    t.diffSinger = characterYaml.contains ("singer_type: diffsinger") || folder.getChildFile ("dsconfig.yaml").existsAsFile();

    const auto bundled = folder.getChildFile ("dsvocoder");
    t.documents = documentsIn (folder, bundled, t.fingerprint);

    for (const auto& d : t.documents)
        if (kindOf (d.name) == 3 && t.credits.length() < maxCreditsChars)   // credits
            t.credits << (t.credits.isEmpty() ? "" : "\n") << d.text.trim();
    if (t.credits.length() > maxCreditsChars)
        t.credits = t.credits.substring (0, maxCreditsChars) + "...";

    if (t.diffSinger)
    {
        t.hasVocoder = true;
        auto& v = t.vocoder;

        if (bundled.getChildFile ("vocoder.yaml").existsAsFile() && ! bundled.isSymbolicLink())
        {
            v.folder = bundled;
            v.bundled = true;
        }
        else
        {
            v.name = valueOf (dsconfig, "vocoder", ':');
            v.folder = sharedVocoder (vocodersFolder, v.name);
        }

        if (v.folder != juce::File())
        {
            if (const auto n = valueOf (textOf (v.folder.getChildFile ("vocoder.yaml")), "name", ':'); n.isNotEmpty())
                v.name = n;

            juce::String vocoderPrint;
            v.documents = documentsIn (v.folder, {}, vocoderPrint);
            t.fingerprint << "|vocoder:" << vocoderPrint;

            for (const auto& d : v.documents)
                if (const auto line = nonCommercialLineIn (d.text); line.isNotEmpty())
                {
                    v.nonCommercial = true;
                    v.nonCommercialLine = line;
                    break;
                }
        }
    }

    t.fingerprint = juce::String::toHexString (t.fingerprint.hashCode64());
    return t;
}

juce::String songCredits (const std::vector<VoiceTerms>& voices, const juce::String& appName)
{
    juce::StringArray blocks;

    for (const auto& v : voices)
    {
        juce::StringArray lines;
        lines.add ("Voice: " + v.name + (v.diffSinger ? " (DiffSinger)" : " (UTAU)"));
        if (v.author.isNotEmpty()) lines.add ("Author: " + v.author);
        if (v.web.isNotEmpty())    lines.add ("Web: " + v.web);

        if (v.hasVocoder && v.vocoder.name.isNotEmpty())
            lines.add ("Vocoder: " + v.vocoder.name + (v.vocoder.bundled ? " (comes with the voice)" : "")
                       + (v.vocoder.nonCommercial ? "; its licence: " + v.vocoder.nonCommercialLine : juce::String()));

        if (v.credits.isNotEmpty())
        {
            lines.add ("");
            lines.add (v.credits);
        }

        blocks.add (lines.joinIntoString ("\n"));
    }

    blocks.add ("Made with " + appName);
    return blocks.joinIntoString ("\n\n") + "\n";
}

} // namespace label::vocal
