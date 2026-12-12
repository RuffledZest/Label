#pragma once

#include "vocal/core/VocalScore.h"

#include <juce_audio_basics/juce_audio_basics.h>

/** Songs from other singing tools and DAWs (Vocal Pro step 7): MIDI files, UTAU's UST and
    OpenUtau's USTX, read into one shape Label can add to a song as tracks.

    Plain terms: each format counts time in ticks of a quarter note (MIDI: the file says how many;
    UST: 480; USTX: its "resolution", 480 by default). Here everything becomes quarter-note beats
    from the song's start, with the tempo changes and the time signature the file has. Session
    turns that into Label's tracks, clips and tempo map (Label's beat is the time signature's
    denominator note, so a song in 6/8 converts there).

    Written from the formats as documented and as files show them; no code from UTAU, OpenUtau
    or any other tool. */
namespace label::vocal
{

struct ImportedPart
{
    juce::String name;
    std::vector<ScoreNote> notes;   // quarter-note beats from the song's start, sorted
    bool vocal = true;              // false: a MIDI track without lyrics (an instrument part)

    /** The voice as the file names it: UST's VoiceDir (a path, often "%VOICE%name"), USTX's
        singer (a name). Empty: none. */
    juce::String voice;
    juce::String language;          // "ja", "en", or empty (Label's default)
};

struct ImportedSong
{
    juce::String format;            // "MIDI", "UST", "USTX"

    /** (quarter-note beat, BPM), the first at beat 0. */
    std::vector<std::pair<double, double>> tempos { { 0.0, 120.0 } };

    int numerator = 4, denominator = 4;
    bool hasTimeSignature = false;

    std::vector<ImportedPart> parts;
    juce::StringArray warnings;     // things left out, worth telling the user

    /** Seconds at a quarter-note beat, on `tempos`. */
    double secondsAt (double beat) const;
};

/** Is this a file importSong reads (by extension: .mid, .midi, .ust, .ustx)? */
bool isSongFile (const juce::File&);

/** Reads a song file. On failure: empty parts, and why in `error`. */
ImportedSong importSong (const juce::File&, juce::String& error);

/** The readers, for tests. */
ImportedSong readMidiSong (const juce::MidiFile&, juce::String& error);
ImportedSong readUst (const juce::String& text, juce::String& error);
ImportedSong readUstx (const juce::String& text, juce::String& error);

/** A lyric as UTAU and OpenUtau files write it, as Label sings it: a VCV prefix goes ("a か" ->
    "か"), OpenUtau's extensions ("+~", "+*") become "+", and rests ("R") become empty. */
juce::String importedLyric (const juce::String&);

/** "ja" if the lyrics are kana or romaji, "en" if they're mostly other words, else empty. */
juce::String guessLanguage (const std::vector<ScoreNote>&);

} // namespace label::vocal
