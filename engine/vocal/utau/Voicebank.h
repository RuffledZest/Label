#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <memory>
#include <unordered_map>

namespace label::vocal
{

/** One line of an oto.ini: where a sound (alias) is in a recording, and how it joins
    its neighbours. All times are milliseconds.

        file.wav=alias,offset,consonant,cutoff,preutterance,overlap

    - offset: where the sound starts in the file.
    - consonant: the part after offset that is never stretched (the consonant).
    - cutoff: where the sound ends. Negative: that many ms after offset. Positive:
      that many ms before the end of the file. Zero: the end of the file.
    - preutterance: how far before the note's start the sound begins, so the vowel
      lands on the beat (a consonant is sung slightly early).
    - overlap: how long this sound crossfades with the previous one.
*/
struct OtoEntry
{
    juce::String alias;
    juce::File file;
    double offset = 0, consonant = 0, cutoff = 0, preutterance = 0, overlap = 0;

    /** Length of the usable sound, given the file's length (cutoff resolved). */
    double lengthMs (double fileLengthMs) const;
};

/** Parses oto.ini text. Wave files are resolved against `folder`. An empty alias
    means the file name without its extension (the UTAU convention). */
std::vector<OtoEntry> parseOto (const juce::String& text, const juce::File& folder);

/** A UTAU voicebank: a folder of recordings with one or more oto.ini files (banks
    with several pitches or expressions keep one per subfolder).

    Label never ships or downloads voices: this only reads a folder the user picked. */
class Voicebank
{
public:
    /** Loads the bank in `folder` (or a single bank folder inside it). On failure,
        returns nullptr and says why in `error`. */
    static std::shared_ptr<const Voicebank> load (const juce::File& folder, juce::String& error);

    /** Builds a bank from oto.ini text (tests and tools). */
    static std::shared_ptr<const Voicebank> fromOto (const juce::String& otoText, const juce::File& folder,
                                                     const juce::String& prefixMap = {});

    const juce::String& getName() const noexcept        { return name; }
    const juce::File& getFolder() const noexcept        { return folder; }
    /** character.txt's image (a portrait shown next to the track), if any. */
    const juce::File& getImage() const noexcept         { return image; }
    size_t size() const noexcept                         { return entries.size(); }

    /** The entry for an alias, or nullptr. If several oto.ini lines share an alias,
        the first one wins (UTAU's behaviour). */
    const OtoEntry* find (const juce::String& alias) const;

    /** The bank's breath for a note at this pitch: recorded under a name each bank picks for itself
        ("息", "br", "breath1", ...). nullptr if it has none. One that ends a vowel ("a息 R") isn't
        meant: it would sing the vowel first. */
    const OtoEntry* breathFor (int midiNote) const;

    /** Every alias once, in oto.ini order (the Vocal Editor's sound picker). */
    juce::StringArray aliases() const;

    /** prefix.map: text added before/after aliases for notes at this MIDI pitch
        (banks with several pitches use it, e.g. "あ" -> "あ_C4"). */
    struct Affix { juce::String prefix, suffix; };
    const Affix& affixFor (int midiNote) const;

    /** "C4" -> 60 (C4 is middle C, as in UTAU); -1 if it isn't a note name. */
    static int noteNumberFromName (const juce::String&);

private:
    void add (std::vector<OtoEntry>);
    void readPrefixMap (const juce::String& text);

    juce::String name;
    juce::File folder, image;
    std::vector<OtoEntry> entries;
    std::unordered_map<std::string, size_t> byAlias;
    std::array<Affix, 128> affixes;
    std::vector<size_t> breaths;    // entries that are breaths, in oto.ini order
};

} // namespace label::vocal
