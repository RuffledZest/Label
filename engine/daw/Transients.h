#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>
#include <vector>

/** Finding the hits in an audio file: drum hits, plucks, the start of each sung or played note
    (time and pitch, step 5: docs/plan-time.md). The window shows them faintly on a clip that
    follows the tempo; a click on one makes it a warp marker (daw/WarpMarkers).

    Plain terms: the file is cut into short overlapping frames (about 23 ms, a new one every
    6 ms), each frame's spectrum is split into bands a semitone wide (so a kick's few low
    frequencies count as much as a hi-hat's many high ones) and compared with the frame before. A
    hit makes many bands louder at once, so the sum of the rises (the "spectral flux") jumps. A
    jump that is the largest nearby and stands well above the rises around it is a hit. Levels are
    taken relative to the file's loudest sample, so a quiet file's hits are found as a loud one's. The frame only says where
    a hit is to within a frame, so each one is then placed to the sample: at the steepest rise of
    the waveform's loudness near it (for a soft note change with no sharp rise, the frame's middle).

    Tracktion has a detector of its own (WarpTimeManager's transient job), but it runs as one of
    its render jobs for a clip, is only polled for being done, and follows one loudness envelope;
    this one runs on Label's own thread, sees each band of the spectrum, and is tested on its own
    (tests/unit/TransientTests.cpp). */
namespace label::transients
{

/** Two hits closer than this are one (the louder rise is kept). */
constexpr double minGapSeconds = 0.05;

/** Quieter than this (a frame's level, dB below the file's loudest sample) is silence: no hits
    are found there. */
constexpr double silenceDb = -60.0;

/** A file whose loudest sample is quieter than this (dB below full scale) is silent throughout. */
constexpr double lowestPeakDb = -90.0;

/** The hits in a mono signal, in seconds from its start, in order. */
std::vector<double> detect (const float* mono, juce::int64 numSamples, double sampleRate);

/** A mono signal read in parts: fills `out` with `count` samples from `start` (zeros past the end). */
using Reader = std::function<void (juce::int64 start, int count, float* out)>;

/** As above, reading the signal through `read` (so a file needn't be held in memory).
    `stop`, checked between blocks, ends it early (then the result is empty). */
std::vector<double> detect (const Reader& read, juce::int64 numSamples, double sampleRate, const std::function<bool()>& stop = {});

struct Result
{
    /** The file was read to its end (worth remembering), even if no hit was found. */
    bool read = false;
    std::vector<double> times;
};

/** The hits in a file (its first two channels mixed to one). Slow for a long file; safe on any
    thread (its own reader; `formats` must outlive the call). `stop` ends it early. */
Result listen (const juce::File&, juce::AudioFormatManager& formats, const std::function<bool()>& stop = {});

} // namespace label::transients
