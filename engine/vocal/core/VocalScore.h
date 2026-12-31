#pragma once

#include "vocal/core/TempoMap.h"
#include "vocal/core/VocalNotes.h"
#include <optional>

namespace juce { class MidiFile; class MidiMessageSequence; }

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
    SoundEdits sounds;              // the Vocal Editor's sound edits (empty: automatic)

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
                      "vibratoDelay"?, "glide"?, "sounds"?, "soundsFor"? }, ... ]   (beats; absent = automatic)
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

/** One track of a MIDI file as a score: its notes, each with the lyric event at its start, in
    beats (quarter notes) from the file's start. */
Score readMidiTrack (const juce::MidiMessageSequence&, double ticksPerBeat);

/** A lyrics language as Label keeps it: a code a voice names its languages with ("ja", "en", "zh", ...).
    Anything that can't be one is Japanese, the default. (It becomes part of a file's name: dsdict-zh.yaml.) */
juce::String languageCode (const juce::String&);

/** A typed lyric line as syllables, one per note: Japanese ("ja": kana or romaji, by mora,
    kana::splitLyrics), English ("en": by word, a "+" per further syllable, english::splitLyrics), or
    another language: by word as typed, and each Chinese character by itself. */
juce::StringArray splitLyrics (const juce::String& text, const juce::String& language);

/** Which notes a lyric line goes onto, and what to do with syllables left over. */
struct LyricTarget
{
    std::vector<int> indices;   // these notes (indices into score.notes), in time order; empty: from `from`
    int from = 0;               // without indices: every note from this index on
    bool create = false;        // syllables left over become new notes after the last note
};

struct LyricResult
{
    int assigned = 0, unused = 0, created = 0;
};

/** Gives the target notes, in time order, the syllables (one each), as Label's piano roll does
    (Session's clip.setLyrics): notes past the end of the line keep their lyrics. With `create`,
    syllables left over become new notes after the score's last note, each as long as and at the
    pitch of the last target note (or the last note, or a beat at middle C in an empty score). */
LyricResult applyLyrics (Score&, const juce::StringArray& syllables, const LyricTarget&);

/** Every note from the first gets a syllable of the line (the step 2 plugin window's lyric line). */
void applyLyrics (Score&, const juce::String& text, const juce::String& language);

/** A line of the Lyrics panel onto one phrase's notes (`count` of them, in time order): each note
    gets the next syllable; notes left over hold the last one ("+"); syllables left over are sung on
    the last note, split evenly into one part per syllable it then has. `split` lists the syllables
    of its parts after the first (empty: no split). */
struct LinePlan
{
    juce::StringArray lyrics;   // one per note
    juce::StringArray split;
};

LinePlan planLyricLine (const juce::StringArray& syllables, int count);

} // namespace label::vocal
