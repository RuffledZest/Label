#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <optional>
#include <vector>

/** A beat in a recording, written as notes for a drum kit: beatbox an idea, tap it on a table, or
    give a drum loop other drums.

    Plain terms: daw/Transients finds when something is hit. Here each hit is listened to for a
    moment to tell a kick, a snare and a hi-hat apart by where its sound is: low, in the middle or
    high. One drum per hit: a hi-hat played together with a kick is lost under it. The louder the
    hit, the harder the note. Timing stays as played (Quantize is a step of its own). */
namespace label::drumhits
{

namespace te = tracktion::engine;

/** General MIDI's notes, which every kit of Label's follows. */
constexpr int kick = 36, snare = 38, hat = 42;

/** What a hit adds to what was already sounding (a kick rings on under the next hi-hat): how loud it
    is, and how much of it is below 150 Hz and above 3 kHz (shares, 0 to 1). */
struct Sound
{
    float level = 0, low = 0, high = 0;
};

/** `samples` (mono) has the moment before the hit, `numBefore` long (it can be 0), and then the first
    moment of the hit. */
Sound soundOf (const float* samples, int numBefore, int numHit, double sampleRate);

/** The drum it sounds like. */
int drumOf (Sound);

struct Hit
{
    double time = 0;    // seconds of the file
    int note = 0;
    int velocity = 0;   // 1 to 127

    bool operator== (const Hit&) const = default;
};

/** When something is hit (seconds, in order): what daw/Transients hears in the whole sound, and in its
    treble alone. A hi-hat over a snare that still rings hardly changes the whole, but it does that. */
std::vector<double> timesIn (const std::vector<float>& mono, double sampleRate);

/** The drums hit at those times. Each drum's loudest hit is a full note, the others as much softer
    as they were played; what's 40 dB quieter than the loudest of all is a noise, not a hit. */
std::vector<Hit> hear (const std::vector<float>& mono, double sampleRate, const std::vector<double>& times);

/** Both, for a part of a file (seconds; the hits' times are the file's). Empty if it can't be read.
    Any thread; it takes a moment. */
std::optional<std::vector<Hit>> hearFile (const juce::File&, juce::AudioFormatManager&, juce::Range<double> part);

/** Puts a MIDI clip on `track` where the audio clip is, playing the hits, and mutes the audio clip.
    Undoable through the edit's undo manager. Null if there was nothing to write. */
te::MidiClip* write (te::WaveAudioClip&, const std::vector<Hit>&, te::AudioTrack& track);

} // namespace label::drumhits
