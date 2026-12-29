#pragma once

#include "vocal/core/VocalScore.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <map>

/** Songs from other singing tools and DAWs (Vocal Pro step 7): MIDI files, UTAU's UST and
    OpenUtau's USTX, read into one shape Label can add to a song as tracks.

    Plain terms: each format counts time in ticks of a quarter note (MIDI: the file says how many;
    UST: 480; USTX: its "resolution", 480 by default). Here everything becomes quarter-note beats
    from the song's start, with the tempo changes and the time signature the file has. Session
    turns that into Label's tracks, clips and tempo map (Label's beat is the time signature's
    denominator note, so a song in 6/8 converts there).

    Written from the formats as documented and as files show them; no code from UTAU, OpenUtau
    or any other tool. UTAU's pitch bends (Mode2) have no official description; what their fields
    mean was read from OpenUtau's UST reader (MIT licence), which documents them: PBS is the first
    point (ms from the note's start; tenths of a semitone from the note), PBW the ms between
    points, PBY each later point's tenths of a semitone, PBM each segment's shape. */
namespace label::vocal
{

struct ImportedPart
{
    juce::String name;
    std::vector<ScoreNote> notes;   // quarter-note beats from the song's start, sorted
    bool vocal = true;              // false: a MIDI track without lyrics (an instrument part)
    bool drums = false;             // a MIDI file's channel 10: an instrument part for the drum kit

    /** The voice as the file names it: UST's VoiceDir (a path, often "%VOICE%name"), USTX's
        singer (a name). Empty: none. */
    juce::String voice;
    juce::String language;          // "ja", "en", or empty (Label's default)

    /** UST pitch bends (Mode2) as Label's pitch curve: (quarter-note beat from the song's start,
        cents from the flat line of the note sounding then). Empty: no bends. They are drawn
        against flat notes, so a part with them sings with automatic pitch off. */
    std::vector<std::pair<double, float>> pitchCurve;

    /** A MIDI file's controller lanes (instrument parts only), by Label's lane key ("cc1",
        "cc64", "pitchBend"): (quarter-note beat from the song's start, value in MIDI's units:
        0-127 for a CC, -8192..8191 for pitch bend), in file order, from the part's own channel
        (the one with most notes; a file with its whole song on one track has a part for each). Left out: channel-mode messages (CC 120-127: all notes off,
        reset controllers, ...), bank select (0, 32) and the RPN/NRPN set-up (6, 38, 96-101). */
    std::map<juce::String, std::vector<std::pair<double, int>>> controllers;
};

struct ImportedSong
{
    juce::String format;            // "MIDI", "UST", "USTX"

    /** (quarter-note beat, BPM), the first at beat 0. */
    std::vector<std::pair<double, double>> tempos { { 0.0, 120.0 } };

    int numerator = 4, denominator = 4;
    bool hasTimeSignature = false;

    /** Time-signature changes after the first: from bar `bar` (1-based), `numerator` beats of
        `denominator` notes. Each on a bar line of the one before it. */
    struct Meter
    {
        int bar = 1, numerator = 4, denominator = 4;
    };
    std::vector<Meter> meters;

    std::vector<ImportedPart> parts;
    juce::StringArray warnings;     // things left out, worth telling the user

    /** Seconds at a quarter-note beat, on `tempos`. */
    double secondsAt (double beat) const;

    /** The quarter-note beat at a time in seconds, on `tempos`. */
    double beatAt (double seconds) const;
};

/** The file's time-signature changes for a song that begins in numerator/denominator and keeps that beat
    note throughout, as Label's do: one with another beat becomes the same length of bar on the song's (6/8
    is 3/4 in 4/4). One that can't be, or that then falls inside a bar, goes to `leftOut`; those after it
    stay where they are in the music, whatever bar number that makes them. */
std::vector<ImportedSong::Meter> metersOnBeat (const ImportedSong&, int numerator, int denominator, int maxNumerator,
                                               std::vector<ImportedSong::Meter>& leftOut);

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

/** One UST note's pitch bend as its fields have it (PBS, PBW, PBY, PBM), before the tempo is
    known. Empty `pbs`: the note has none. */
struct UstBend
{
    juce::String pbs, pbw, pby, pbm;
};

/** The pitch curve for a part's notes and their bends (one per note, in the same order): each
    note's points as OpenUtau reads them (a note right after another starts at that note's pitch),
    shaped (s: straight, r: easing out, j: easing in, empty: both), held to the note's end, a later
    note's bend over an earlier one's, sampled every 10 ms. See ImportedPart::pitchCurve. */
std::vector<std::pair<double, float>> pitchCurveFrom (const std::vector<ScoreNote>&, const std::vector<UstBend>&,
                                                      const ImportedSong& tempoMap);

/** "ja" if the lyrics are kana or romaji, "en" if they're mostly other words, else empty. */
juce::String guessLanguage (const std::vector<ScoreNote>&);

} // namespace label::vocal
