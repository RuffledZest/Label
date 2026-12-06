#pragma once

#include "vocal/core/TempoMap.h"
#include "vocal/core/VocalNotes.h"
#include <optional>

namespace juce { class MidiFile; }

namespace label::vocal
{

/** What a note without a lyric sings. */
inline const char* defaultLyric = "a";

/** The curves' names in project.json, the plugin's state and the UI: "pitch", "volume", "gender",
    "tension", "breath". */
const char* paramName (Param);
std::optional<Param> paramNamed (const juce::String&);

/** The value range a curve is kept in: pitch ±1200 cents, volume -48..+12 dB, the rest -1..1. */
juce::Range<float> paramRange (Param);

/** A curve in beats: (beat, value) points, sorted. */
using BeatCurve = std::vector<std::pair<double, float>>;

/** A note of a Score, in beats. */
struct ScoreNote
{
    double start = 0, length = 1;   // beats
    int pitch = 60;                 // MIDI note number
    int velocity = 100;             // 1..127 (100 sings at full level, as in Label's piano roll)
    juce::String lyric;             // empty: sings defaultLyric
    NoteExpression expression;      // negative values: automatic

    double end() const              { return start + length; }
    bool operator== (const ScoreNote&) const = default;
};

/** A vocal part on its own, in beats: what the Label Vocal plugin keeps in the host's project
    (M7). Label's own vocal tracks keep the same things in Tracktion MIDI clips (daw/Vocals.h);
    both write them in the same JSON shape (see toJson), so a part can move between them.

    Beats rather than seconds, so a part follows its song's tempo. */
struct Score
{
    std::vector<ScoreNote> notes;                           // sorted by start
    std::array<BeatCurve, (size_t) Param::count> curves;    // each sorted, in its paramRange
    float strength = 1.0f;                                  // auto-pitch strength, 0..2

    bool isEmpty() const;
    bool operator== (const Score&) const = default;
};

/** Sorts the notes and curve points, drops notes that can't be sung (non-finite, too short),
    clamps everything into range. */
Score tidied (Score);

/** The score as project.json writes a vocal clip:

        "notes":  [ { "pitch", "start", "length", "velocity", "lyric"?, "vibratoDepth"?, "vibratoRate"?,
                      "vibratoDelay"?, "glide"? }, ... ]          (beats; absent = automatic)
        "curves": { "pitch": [beat, value, beat, value, ...], ... }   (only curves with points)
        "expression": auto-pitch strength

    written into `object` (other properties are left alone). */
void writeJson (const Score&, juce::DynamicObject& object);

/** Reads what writeJson wrote, leniently: a note or point that isn't valid is skipped, values
    are clamped, missing fields take their defaults. */
Score readJson (const juce::var& object);

/** The score as the renderer wants it: notes in seconds from the song's start, placed with the
    song's tempo (each note's `source` is its index in score.notes), and the curves in seconds. */
std::vector<VocalNote> notesInSeconds (const Score&, const TempoMap&);
Expression expressionInSeconds (const Score&, const TempoMap&);

/** The same at one tempo for the whole song (nothing for a tempo that isn't positive). */
std::vector<VocalNote> notesInSeconds (const Score&, double bpm);
Expression expressionInSeconds (const Score&, double bpm);

/** A MIDI file as a score: the notes of one track (the one with the most notes among tracks with
    lyrics, or with the most notes if none has lyrics), in beats from the file's start, each with
    the lyric event at its start (decoded as UTF-8, or Shift-JIS as Japanese MIDI files often are;
    karaoke marks such as "/", "\\" and a trailing "-" are dropped). The file's tempo isn't used:
    the part plays at its host's tempo. Empty, with the reason in `error`, if it has no notes or
    counts time in SMPTE frames rather than beats. */
Score readMidiFile (const juce::MidiFile&, juce::String& error);

/** Gives the notes, in order, the syllables of a typed lyric line: Japanese ("ja": kana or romaji,
    kana::splitLyrics) or English ("en": english::splitLyrics). Notes past the end of the line keep
    their lyrics. */
void applyLyrics (Score&, const juce::String& text, const juce::String& language);

} // namespace label::vocal
