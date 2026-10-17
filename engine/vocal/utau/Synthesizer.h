#pragma once

#include "vocal/utau/Phonemizer.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <future>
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

/** One voicebank sound, analysed. Spectra are stored per frame as `bins` floats. */
struct SoundAnalysis
{
    int frames = 0, bins = 0, fftSize = 0;
    std::vector<double> f0;         // Hz per frame; 0 = unvoiced (a consonant like s, k)
    std::vector<float> logSpectrum; // natural log of the power spectral envelope
    std::vector<float> aperiodicity;
    double lengthMs = 0;            // the usable sound, offset to cutoff
    double medianF0 = 0;            // the pitch it was recorded at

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

/** A rendered phrase: mono audio at voiceSampleRate, whose first sample plays at `start`
    (seconds on the timeline; it begins a little before the first note, by the first
    sound's preutterance). */
struct RenderedPhrase
{
    double start = 0;
    juce::AudioBuffer<float> audio;
};

/** The pitch the melody asks for at time t (MIDI note number, fractional), with Label's
    default expression: a short glide into each new note and a gentle vibrato that
    fades in on long notes. M4's Vocal Editor will let the user shape all of it. */
double pitchAt (const Phrase&, double t);

/** Sings one phrase. Lyrics the bank has no sound for are added to `missing`.
    Returns an empty buffer if `cancel` becomes true. */
RenderedPhrase renderPhrase (const Voicebank&, const Phrase&, AnalysisCache&, juce::StringArray& missing,
                             const std::atomic<bool>* cancel = nullptr);

} // namespace label::vocal
