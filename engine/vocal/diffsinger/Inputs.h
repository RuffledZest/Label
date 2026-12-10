#pragma once

#include "vocal/core/VocalNotes.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

/** From notes to DiffSinger model inputs (M6 step 4).

    A DiffSinger voice is a chain of neural networks (duration, pitch, variance, acoustic,
    vocoder; docs/design-diffsinger.md section 2). The networks do the singing; everything they
    are fed is prepared here, in plain C++ with no model loaded, so all of it is unit-tested:

      1. words to phonemes, from the voice's dictionary (phonemize);
      2. where each phoneme starts: the duration model's suggested lengths fitted to the notes, so
         that every vowel lands on its note (fitTimings; defaultLengths when the voice has no
         duration model);
      3. the frame grid every later model works on: silence padding around the phrase and phoneme
         lengths in frames with the exact rounding rule the models were trained with (FrameGrid);
      4. what the encoders and the pitch model read: word divisions, note lengths and rests
         (wordDivisions, noteInputs);
      5. Label's lanes sampled onto the frames and mapped onto the voice's curves (sample,
         pitchLine, applyUserOffsets, keyShift);
      6. where the rendered audio goes on the timeline (FrameGrid::start).

    The rules match what DiffSinger voices expect, as OpenUtau (MIT) implements them; this is
    Label's own code, written from those rules (read at OpenUtau commit 08222cb). */
namespace label::vocal::diffsinger
{

//==============================================================================
/** What kind of sound a phoneme is (dsdict.yaml's "symbols" list). A glide is "semivowel" or
    "liquid" there; every other type that isn't "vowel" is a consonant. */
enum class SymbolKind { consonant, vowel, glide };

/** A voice's pronunciation dictionary and phoneme list, as loaded from its folder (step 3 reads
    the files; the tests fill it by hand). */
struct Dictionary
{
    std::map<std::string, std::vector<std::string>> words; // word (lower case) -> phonemes
    std::map<std::string, SymbolKind> symbols;             // every phoneme the dictionary uses
    std::map<std::string, int64_t> tokens;                 // phonemes.txt: phoneme -> model id
    /** For a multi-language voice, the language its phonemes are written with: "en" finds
        "en/aa" for a lyric's "aa". Empty for single-language voices. */
    std::string language;
    /** The lyrics' language the voice was loaded for ("ja" or "en"), single- or multi-language.
        With "en", an English word the dictionary lacks is spelled with the CMU dictionary
        (english::pronounce) instead of being read as phonemes: English DiffSinger voices often
        list only phonemes ("aa" -> "en/aa") and leave words to the editor, as OpenUtau does. */
    std::string lyricsLanguage;

    /** SP (silence) and AP (breath) count as vowels: each is a note's main sound. */
    bool isVowel (const std::string& symbol) const;
    bool isGlide (const std::string& symbol) const;

    /** A phoneme as the voice spells it ("aa" or "en/aa"), if both the dictionary and the
        phoneme list know it. */
    std::optional<std::string> spell (const std::string& symbol) const;
};

/** Silence and breath, the two phonemes every DiffSinger voice has. */
inline const std::string silence = "SP", breath = "AP";

//==============================================================================
/** One phoneme of a phrase. */
struct Phone
{
    std::string symbol;  // as the voice spells it ("aa", or "en/aa" in a multi-language voice)
    bool vowel = false;  // per the dictionary (SP and AP count as vowels)
    /** The group it belongs to: 0 = the phrase's opening silence and the consonants sung before
        the first note; group g > 0 starts on a note's vowel (Phonemized::groups). */
    int group = 0;
    int word = 0;        // which word of the phrase it was spelled from
    double start = 0;    // timeline seconds, filled by fitTimings
    double end = 0;
};

/** A run of phonemes from one note's vowel up to the next note's vowel: the consonants of the
    next word ("bl" of "blind") belong to the end of the note before it. */
struct Group
{
    double position = 0; // timeline seconds where its first phoneme is sung (a note start; group 0: before the phrase)
    int pitch = 60;      // MIDI note of the note it starts on
    int note = -1;       // which note of the phrase (-1 for group 0)
    int firstPhone = 0;  // index into Phonemized::phones
    int phoneCount = 0;
};

/** A phrase's phonemes, before and after timing. */
struct Phonemized
{
    std::vector<Phone> phones;   // phones[0] is the opening "SP"
    std::vector<Group> groups;   // groups[0] = the opening "SP" + consonants before the first note
    double end = 0;              // timeline seconds where the last note ends
    /** Notes whose lyric the voice can't sing, with what it didn't know (by the note's index in
        the phrase). Such a word is sung as silence rather than guessed. */
    std::vector<std::pair<int, std::string>> unrecognised;
    /** Per word (Phone::word): the note it starts on (its lyric's note). */
    std::vector<int> wordNotes;
};

/** How long before the first note the duration model is told the phrase starts (OpenUtau's
    500 ms); it only feeds the first group's word_dur. */
constexpr double leadInSeconds = 0.5;

/** Spells a phrase's lyrics with the voice's dictionary and shares each word's phonemes among
    its notes. A note whose lyric starts with "+" continues the word before it; each vowel starts
    a note (in consonant-glide-vowel, "kwa", the glide does), extra vowels stay on the last note,
    extra notes hold the last vowel. A lyric the dictionary doesn't have is read as phonemes
    ("k a"), as OpenUtau does. Timings are left at 0: see fitTimings.

    A word spelled by hand in the Vocal Editor (the first sound edit of its first note: its
    phonemes, space-separated, VocalNote::sounds) is sung with that spelling, if the voice knows
    every phoneme in it; otherwise the dictionary's spelling is used. */
Phonemized phonemize (const Phrase&, const Dictionary&);

/** Which note of the phrase each phoneme is shown under in the Vocal Editor: a vowel under its
    own note, a consonant under the note of the vowel after it (the "k" of く under く, though it is
    timed at the end of the note before), the consonants after the phrase's last vowel under the
    last note. phones[0], the opening silence: -1. */
std::vector<int> shownOn (const Phonemized&);

/** The user's timing edits, after fitTimings: the k-th phoneme shown under a note (shownOn, in
    order) starts its edit's leadMs earlier (+) or later (-), and the phoneme before it ends
    there. Every phoneme keeps at least one frame. */
void applyTimingEdits (Phonemized&, const Phrase&, double frameSeconds);

/** The duration model's inputs for a phonemized phrase (all [1, n] arrays). */
struct DurationInputs
{
    std::vector<int64_t> tokens;    // per phoneme
    std::vector<int64_t> wordDiv;   // phonemes per group
    std::vector<int64_t> wordDur;   // frames per group
    std::vector<int64_t> phMidi;    // per phoneme: the note it is sung on
};

/** `dictionary` gives the token numbers: each model folder has its own phoneme list. */
DurationInputs durationInputs (const Phonemized&, const Dictionary&, double frameSeconds);

/** Phonemes to a model's token numbers. Throws std::invalid_argument naming a phoneme the
    model's list doesn't have. */
std::vector<int64_t> tokenize (const std::vector<std::string>& symbols, const Dictionary&);

/** Lengths in frames for a voice without a duration model: consonants get `consonantSeconds`
    (at most half of their group, shared), vowels share the rest, so that fitTimings keeps them. */
std::vector<double> defaultLengths (const Phonemized&, double frameSeconds, double consonantSeconds = 0.06);

/** Places every phoneme: the consonants before the first note keep their suggested lengths and
    end on it; every later group is stretched to run from its note to the next group's (the last
    to the phrase's end). `lengths` has one entry per phoneme, in frames (the duration model's
    output, or defaultLengths). Throws std::invalid_argument on a length count that doesn't
    match. */
void fitTimings (Phonemized&, const std::vector<double>& lengths, double frameSeconds);

//==============================================================================
/** Lengths in milliseconds to whole frames by rounding the running total, the way DiffSinger's
    training data was made: boundary = round_half_even (total / frame + 0.5). Rounding each length
    on its own would let the phrase's end drift against the beat. */
std::vector<int64_t> toFrames (const std::vector<double>& seconds, double frameSeconds);

/** The frames a phrase is rendered on. */
struct FrameGrid
{
    static constexpr int headFrames = 8, tailFrames = 8; // silence before and after, as trained

    double frameSeconds = 512.0 / 44100.0;
    double start = 0;                  // timeline seconds of frame 0 (and of the audio's first sample)
    std::vector<std::string> symbols;  // padded: "SP", the phonemes (with an "SP" in any gap), "SP"
    std::vector<int64_t> durations;    // frames per padded phoneme
    std::vector<int> phone;            // index into Phonemized::phones, -1 for padding
    int64_t totalFrames = 0;

    double timeOfFrame (int64_t frame) const     { return start + (double) frame * frameSeconds; }
};

/** The grid for timed phonemes (after fitTimings). The opening "SP" of Phonemized becomes the
    8-frame head; the phonemes after it keep their timings. Throws std::invalid_argument for
    a phoneme that ends before it starts. */
FrameGrid frameGrid (const Phonemized&, double frameSeconds);

/** word_div and word_dur for the pitch and variance encoders, which read words as "a vowel and
    what follows it": the head silence with any consonants before the first vowel, one word per
    vowel, and the tail silence on its own. */
struct Words
{
    std::vector<int64_t> div, dur;
};

Words wordDivisions (const FrameGrid&, const Phonemized&);

/** The pitch model's note inputs, with the padding and gaps as rest notes. */
struct NoteInputs
{
    std::vector<float> midi;      // note number; a rest takes its nearest sung neighbour's
    std::vector<int64_t> frames;  // sums to the grid's totalFrames
    std::vector<bool> rest;
    std::vector<int> note;        // which note of the phrase each entry belongs to (padding: the nearest)
};

NoteInputs noteInputs (const Phrase&, const Phonemized&, const FrameGrid&);

/** Lengths whose total must be `total`: the last one absorbs the difference, borrowing from the
    ones before it if it would go negative. Throws std::invalid_argument if it can't. */
std::vector<int64_t> fitSum (std::vector<int64_t> frames, int64_t total);

//==============================================================================
/** A curve's value on every frame of the grid. */
std::vector<float> sample (const Curve&, const FrameGrid&);

/** The pitch line in note numbers on every frame when the voice has no pitch model: a vowel is
    sung at its note's pitch and a consonant at the pitch of the vowel after it (so "l" of "love"
    leads into its note), plus the user's pitch lane (cents). With a pitch model, its output
    replaces these steps and the lane is added the same way (step 6). */
std::vector<float> pitchLine (const Phonemized&, const FrameGrid&, const Expression&);

/** Note numbers to frequencies (Hz), the acoustic model's and the vocoder's f0. */
std::vector<float> toHz (const std::vector<float>& noteNumbers);

/** The variance curves the acoustic model reads. The variance model predicts them; Label's
    lanes are added on top, so a lane at 0 means "as the voice would sing it":
    Volume dB -> energy dB, Breath ±1 -> ±12 dB, Tension ±1 -> ±5; then clamped as DiffSinger
    expects (energy, breathiness and voicing -96..0 dB, tension -10..10). Curves the model didn't
    predict stay empty. */
struct Variance
{
    std::vector<float> energy, breathiness, voicing, tension;
};

void applyUserOffsets (Variance&, const FrameGrid&, const Expression&);

/** The acoustic model's "gender" input from Label's Gender lane: +1 (deeper) is 3 semitones of
    formants down, as in Label's UTAU voices, expressed as a share of the range the voice was
    trained to shift (dsconfig's augmentation_args.random_pitch_shifting.range, e.g. -5..5).
    Clamped to that range. */
std::vector<float> keyShift (const FrameGrid&, const Expression&, float rangeLow, float rangeHigh);

} // namespace label::vocal::diffsinger
