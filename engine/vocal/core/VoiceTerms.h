#pragma once

#include <juce_core/juce_core.h>

#include <vector>

/** A voice's own words about how it may be used: its readme, terms, licence and credits files,
    and (for a DiffSinger voice) its vocoder's, so Label can show them when a voice is first used
    and gather credits for a song.

    Plain terms: voicebanks come with text files, often in Japanese and often Shift-JIS, named
    readme.txt, 利用規約.txt, LICENSE.md, credits.txt and so on. Label doesn't judge them. It finds
    them by name, decodes them, and shows them. The one thing it points out is a vocoder whose
    licence text says it is non-commercial (Creative Commons "NC", "NonCommercial"), because a
    voice's own terms can allow commercial use while the vocoder it sings through doesn't, and
    that is easy to miss.

    Reads files only; nothing is run, linked to or sent anywhere. */
namespace label::vocal
{

struct VoiceDocument
{
    juce::String name;          // the file's name, e.g. "readme.txt"
    juce::String path;          // full path
    juce::String text;          // decoded (UTF-8 or Shift-JIS), at most maxDocumentChars
    bool truncated = false;
};

struct VoiceTerms
{
    juce::String name, author, web;
    bool diffSinger = false;
    std::vector<VoiceDocument> documents;

    /** Lines from the voice's credits file(s), for a song's credits; empty if it has none. */
    juce::String credits;

    /** A DiffSinger voice's vocoder: its own (dsvocoder/) or the one it names. */
    struct Vocoder
    {
        juce::String name;
        juce::File folder;      // empty when it isn't installed
        bool bundled = false;   // in the voice's own dsvocoder/ folder
        std::vector<VoiceDocument> documents;
        bool nonCommercial = false;
        juce::String nonCommercialLine;   // the line that says so
    };

    bool hasVocoder = false;
    Vocoder vocoder;

    /** Changes when the documents do (names, sizes, dates): terms read before a voice's update
        are shown again. */
    juce::String fingerprint;
};

constexpr int maxDocumentChars = 200000;

/** Is this a file a voice's author writes for its users (readme, terms, licence, credits)? */
bool isVoiceDocumentName (const juce::String& fileName);

/** Does this text say it may only be used non-commercially? The line that says so, or empty. */
juce::String nonCommercialLineIn (const juce::String& text);

/** Reads a voice folder's terms. `vocodersFolder` is where shared DiffSinger vocoders are
    installed (Preferences); it may be empty. Never throws: a missing file is just left out. */
VoiceTerms readVoiceTerms (const juce::File& voiceFolder, const juce::File& vocodersFolder);

/** A song's credits: one block per voice, in order, then "Made with <app>". */
juce::String songCredits (const std::vector<VoiceTerms>& voices, const juce::String& appName);

} // namespace label::vocal
