#pragma once

#include "vocal/utau/Phonemizer.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <future>
#include <limits>
#include <list>
#include <map>
#include <mutex>

namespace label::vocal
{

/** Label's UTAU renderer: the resampler and the wavtool in one step, using the WORLD
    vocoder (the approach of OpenUtau's built-in WORLDLINE-R).

    Plain terms: WORLD takes a recording apart into three things, measured every
    5 ms: the pitch (F0), the spectral envelope (the shape of the mouth: which
    vowel it is and the voice's character) and the aperiodicity (how breathy or
    noisy it is). To sing a phrase, Label lines up each note's recorded sound on
    the timeline (stretching the vowel to the note's length, never the consonant),
    blends neighbouring sounds where they overlap, replaces the pitch with the
    melody, and has WORLD turn it back into audio. Because the envelope is kept,
    a sound moved up an octave still sounds like the same voice, not a chipmunk.

    A classic UTAU setup renders every note separately and glues the pieces with a
    "wavtool"; doing the whole phrase in one pass gives smooth pitch glides across
    notes.
*/

/** The rate Label renders voices at (most voicebanks are recorded at it). */
constexpr double voiceSampleRate = 44100.0;
constexpr double framePeriodMs = 5.0;

/** Levelling (Vocal Pro step 3, decided 10 Dec 2026 after a listening comparison): each sound is
    brought towards one loudness before it is sung, as UTAU resamplers do, so a bank whose
    recordings vary (Milk English: about 19 dB between its quiet and loud sounds) sings evenly
    instead of some syllables jumping out (and clipping). The target is 3 dB under Teto's typical
    level (-13 dBFS): Teto is recorded hot (her Sakura demo peaked at 0.97 before levelling), and
    levelling to her level made quieter voices export at full scale (an e2e export clipped). A
    sound is turned down by at most `levelMaxCutDb` and up by at most `levelMaxBoostDb` (quiet
    breathy tails stay quiet rather than bring their noise up). */
constexpr double levelTargetDb = -16.0, levelMaxCutDb = 12.0, levelMaxBoostDb = 9.0;

/** The gain (dB) levelling gives a sound of this level: 0 when unmeasured (an unvoiced sound). */
double levelGainDb (double levelDb);

/** One voicebank sound, analysed. Spectra are stored per frame as `bins` floats. */
struct SoundAnalysis
{
    int frames = 0, bins = 0, fftSize = 0;
    std::vector<double> f0;         // Hz per frame; 0 = unvoiced (a consonant like s, k)
    std::vector<float> logSpectrum; // natural log of the power spectral envelope
    std::vector<float> aperiodicity;
    double lengthMs = 0;            // the usable sound, offset to cutoff
    double medianF0 = 0;            // the pitch it was recorded at
    /** Where the vowel a VCV sound is joined from ("a" in "a ら") gives way to the consonant,
        found from the spectrum (0 if it can't be told). */
    double leadInEndMs = 0;
    /** How loud the recording is where it's sung (dBFS): the 90th percentile of 20 ms RMS windows
        over its voiced part. NaN for a sound with almost nothing voiced (an "s", a "k"). */
    double levelDb = std::numeric_limits<double>::quiet_NaN();

    size_t bytes() const            { return (logSpectrum.size() + aperiodicity.size()) * sizeof (float) + f0.size() * sizeof (double); }
};

/** Analyses voicebank sounds once and shares the results between renders.
    Thread-safe: two threads asking for the same sound wait for one analysis.
    Least recently used analyses are dropped past `maxBytes` (renders holding one keep it). */
class AnalysisCache
{
public:
    explicit AnalysisCache (size_t maxBytes = 512u * 1024u * 1024u) : limit (maxBytes) {}

    /** nullptr if the sound's file can't be read. */
    std::shared_ptr<const SoundAnalysis> get (const OtoEntry&);

    /** Analyses without caching. */
    static std::shared_ptr<const SoundAnalysis> analyse (const OtoEntry&);

    size_t bytesUsed() const;

private:
    struct Slot
    {
        std::shared_future<std::shared_ptr<const SoundAnalysis>> result;
        size_t bytes = 0;
        bool ready = false;
        std::list<std::string>::iterator lru;
    };

    mutable std::mutex lock;
    std::map<std::string, Slot> slots;
    std::list<std::string> recent; // most recent first
    size_t total = 0, limit;
};

/** One sound of a rendered phrase, for showing under its note. */
struct SungPhoneme
{
    size_t note = 0;        // index into the phrase
    juce::String alias;     // the voicebank sound ("- か", "a き"); empty if the bank had nothing
    double begin = 0;       // where the sound starts on the timeline (before the note by its preutterance)
    double overlap = 0;     // seconds it crossfades with the sound before
    /** DiffSinger: the phrase index of the first note of the word it's spelled from (each
        phoneme is its own entry there); -1 for a UTAU sound. */
    int word = -1;
};

/** A sound the voicebank lists whose recording can't be used: it isn't there, doesn't open, or ends
    before the part its oto.ini line gives. It is sung as silence. */
struct UnplayableSound
{
    juce::String lyric;
    juce::String file;          // the recording's full path
    bool absent = false;        // no such file (putting it back helps: TrackRenderer::setScore)
    bool operator== (const UnplayableSound&) const = default;
};

/** A rendered phrase: mono audio at voiceSampleRate, whose first sample plays at `start`
    (seconds on the timeline; it begins a little before the first note, by the first
    sound's preutterance). */
struct RenderedPhrase
{
    double start = 0;
    juce::AudioBuffer<float> audio;
    std::vector<SungPhoneme> phonemes;

    /** One value per frame (framePeriodMs) from `start`, in MIDI note numbers:
        basePitch is the automatic line (notes and glides, no vibrato), the line pitch
        curves are drawn relative to; pitch is what is sung (with vibrato and the
        drawn pitch curve). */
    std::vector<float> basePitch, pitch;

    std::vector<UnplayableSound> unplayable;    // each lyric and recording once
};

/** The automatic pitch line at time t (MIDI note number, fractional): each note's pitch
    with a short glide into it (the singer anticipates and settles). `strength` scales
    the glides (0 = steps). A note's own glide time replaces the automatic one. */
double basePitchAt (const Phrase&, double t, float strength = 1.0f);

/** basePitchAt plus vibrato: automatic on long notes (fades in after the note settles),
    or as the note's expression sets it. */
double pitchAt (const Phrase&, double t, float strength = 1.0f);

/** Sings one phrase with the track's expression (curves and auto-pitch strength).
    Lyrics the bank has no sound for are added to `missing`. Returns an empty buffer if
    `cancel` becomes true. */
RenderedPhrase renderPhrase (const Voicebank&, const Phrase&, const Expression&, AnalysisCache&, juce::StringArray& missing,
                             const std::atomic<bool>* cancel = nullptr);

/** As above, with the default expression. */
RenderedPhrase renderPhrase (const Voicebank&, const Phrase&, AnalysisCache&, juce::StringArray& missing,
                             const std::atomic<bool>* cancel = nullptr);

} // namespace label::vocal
