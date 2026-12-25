#include "vocal/utau/Voicebank.h"
#include <unordered_set>
#include "vocal/utau/TextEncoding.h"

namespace label::vocal
{

double OtoEntry::lengthMs (double fileLengthMs) const
{
    const auto end = cutoff < 0 ? offset - cutoff
                   : cutoff > 0 ? fileLengthMs - cutoff
                                : fileLengthMs;
    return std::max (0.0, end - offset);
}

std::vector<OtoEntry> parseOto (const juce::String& text, const juce::File& folder)
{
    std::vector<OtoEntry> result;

    for (auto line : juce::StringArray::fromLines (text))
    {
        line = line.trim();
        const auto equals = line.indexOfChar ('=');

        if (equals <= 0)
            continue;

        const auto fileName = line.substring (0, equals).trim();
        auto fields = juce::StringArray::fromTokens (line.substring (equals + 1), ",", {});

        while (fields.size() < 6)
            fields.add ({});

        OtoEntry entry;
        entry.file = folder.getChildFile (fileName.replaceCharacter ('\\', '/'));
        entry.alias = fields[0].trim();

        if (entry.alias.isEmpty())
            entry.alias = entry.file.getFileNameWithoutExtension();

        entry.offset       = fields[1].trim().getDoubleValue();
        entry.consonant    = fields[2].trim().getDoubleValue();
        entry.cutoff       = fields[3].trim().getDoubleValue();
        entry.preutterance = fields[4].trim().getDoubleValue();
        entry.overlap      = fields[5].trim().getDoubleValue();
        result.push_back (std::move (entry));
    }

    return result;
}

int Voicebank::noteNumberFromName (const juce::String& noteName)
{
    static const juce::String letters ("C D EF G A B");
    const auto s = noteName.trim().toUpperCase();

    if (s.length() < 2)
        return -1;

    const auto semitone = letters.indexOfChar (s[0]);

    if (semitone < 0 || s[0] == ' ')
        return -1;

    auto rest = s.substring (1);
    auto pitch = semitone;

    if (rest.startsWithChar ('#'))     { ++pitch; rest = rest.substring (1); }
    else if (rest.startsWithChar ('B') && rest.length() > 1) { --pitch; rest = rest.substring (1); }

    if (! rest.containsOnly ("-0123456789") || rest.isEmpty())
        return -1;

    const auto note = (rest.getIntValue() + 1) * 12 + pitch;
    return note >= 0 && note < 128 ? note : -1;
}

namespace
{
    /** "息", "吸1", "- 息_C4", "br", "breath 2", "ブレス": a breath's name, and nothing sung before it. */
    bool namesBreath (const juce::String& alias)
    {
        const auto name = (alias.startsWith ("- ") ? alias.substring (2) : alias).trim().toLowerCase();

        for (const auto* start : { "息", "吸", "ブレス", "ぶれす" })
            if (name.startsWith (juce::String::fromUTF8 (start)))
                return true;

        // Not a sound that only starts with those letters ("bra", "br ae", "breathy").
        for (const juce::String start : { "breath", "inhale", "br" })
            if (name.startsWith (start))
                return ! juce::CharacterFunctions::isLetter (name.substring (start.length()).trimStart()[0]);

        return false;
    }
}

const OtoEntry* Voicebank::breathFor (int midiNote) const
{
    // The one recorded for this pitch, else the first.
    const auto& affix = affixFor (midiNote);

    if (affix.prefix.isNotEmpty() || affix.suffix.isNotEmpty())
        for (const auto i : breaths)
            if (entries[i].alias.startsWith (affix.prefix) && entries[i].alias.endsWith (affix.suffix))
                return &entries[i];

    return breaths.empty() ? nullptr : &entries[breaths.front()];
}

void Voicebank::add (std::vector<OtoEntry> more)
{
    for (auto& entry : more)
    {
        const auto key = entry.alias.toStdString();

        if (byAlias.find (key) == byAlias.end())
            byAlias.emplace (key, entries.size());

        if (namesBreath (entry.alias))
            breaths.push_back (entries.size());

        entries.push_back (std::move (entry));
    }
}

void Voicebank::readPrefixMap (const juce::String& text)
{
    for (const auto& line : juce::StringArray::fromLines (text))
    {
        // "C4<tab>prefix<tab>suffix"
        auto parts = juce::StringArray::fromTokens (line, "\t", {});

        if (parts.isEmpty())
            continue;

        const auto note = noteNumberFromName (parts[0]);

        if (note >= 0)
            affixes[(size_t) note] = { parts[1], parts[2] };
    }
}

juce::StringArray Voicebank::aliases() const
{
    juce::StringArray list;
    std::unordered_set<std::string> seen;

    for (const auto& e : entries)
        if (e.alias.isNotEmpty() && seen.insert (e.alias.toStdString()).second)
            list.add (e.alias);

    return list;
}

const OtoEntry* Voicebank::find (const juce::String& alias) const
{
    const auto it = byAlias.find (alias.toStdString());
    return it != byAlias.end() ? &entries[it->second] : nullptr;
}

const Voicebank::Affix& Voicebank::affixFor (int midiNote) const
{
    return affixes[(size_t) juce::jlimit (0, 127, midiNote)];
}

std::shared_ptr<const Voicebank> Voicebank::fromOto (const juce::String& otoText, const juce::File& folder, const juce::String& prefixMap)
{
    auto bank = std::make_shared<Voicebank>();
    bank->folder = folder;
    bank->name = folder.getFileName();
    bank->add (parseOto (otoText, folder));
    bank->readPrefixMap (prefixMap);
    return bank;
}

std::shared_ptr<const Voicebank> Voicebank::load (const juce::File& chosen, juce::String& error)
{
    if (! chosen.isDirectory())
    {
        error = "That isn't a folder. Choose the voicebank's folder (the one with oto.ini in it).";
        return nullptr;
    }

    // Find every oto.ini, up to three folders deep. If the chosen folder only holds one bank
    // folder (a typical unzipped download), that folder is the bank.
    auto findOtos = [] (const juce::File& root)
    {
        juce::Array<juce::File> found;

        for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*", juce::File::findFiles))
        {
            const auto& file = entry.getFile();

            if (file.getFileName().equalsIgnoreCase ("oto.ini")
                && file.getRelativePathFrom (root).retainCharacters ("/\\").length() <= 3)
                found.add (file);
        }

        found.sort();
        return found;
    };

    auto root = chosen;
    auto otos = findOtos (root);

    if (otos.isEmpty())
    {
        error = "\"" + chosen.getFileName() + "\" isn't a voice: a UTAU voicebank has an oto.ini, a DiffSinger voice "
                "a dsconfig.yaml. Choose the folder you unzipped the voice into.";
        return nullptr;
    }

    if (! root.getChildFile ("oto.ini").existsAsFile() && ! root.getChildFile ("character.txt").existsAsFile())
    {
        // Every oto.ini is inside one subfolder (e.g. the folder a download unzipped to): that
        // subfolder is the bank.
        auto common = otos.getFirst().getParentDirectory();

        while (common != root && ! std::all_of (otos.begin(), otos.end(), [&] (const juce::File& f) { return f.isAChildOf (common); }))
            common = common.getParentDirectory();

        root = common;
    }

    auto bank = std::make_shared<Voicebank>();
    bank->folder = root;
    bank->name = root.getFileName();

    // The bank's root oto.ini first, so its aliases win over subfolders'.
    otos.sort();
    std::stable_partition (otos.begin(), otos.end(), [&] (const juce::File& f) { return f.getParentDirectory() == root; });

    for (const auto& oto : otos)
        bank->add (parseOto (readVoicebankText (oto), oto.getParentDirectory()));

    if (bank->entries.empty())
    {
        error = "The voicebank's oto.ini lists no sounds.";
        return nullptr;
    }

    // character.txt: "name=..." and "image=..."; OpenUtau's character.yaml: "name: ...".
    for (const auto& line : juce::StringArray::fromLines (readVoicebankText (root.getChildFile ("character.txt"))))
    {
        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim().toLowerCase();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

        if (key == "name" && value.isNotEmpty())  bank->name = value;
        if (key == "image" && value.isNotEmpty()) bank->image = root.getChildFile (value);
    }

    for (const auto& line : juce::StringArray::fromLines (readVoicebankText (root.getChildFile ("character.yaml"))))
        if (line.trimStart().startsWith ("name:"))
            if (const auto value = line.fromFirstOccurrenceOf (":", false, false).trim().unquoted(); value.isNotEmpty())
                bank->name = value;

    bank->readPrefixMap (readVoicebankText (root.getChildFile ("prefix.map")));
    return bank;
}

} // namespace label::vocal
