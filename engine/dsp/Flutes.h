#pragma once

#include "dsp/ModelParts.h"

#include <array>

namespace label
{

/** Two flutes, calculated (no recordings): the shakuhachi and the shinobue. One note at a time, as the
    real ones: notes that touch are played in one breath, sliding from one to the next, and a note after
    a rest starts with a puff of air from a little below its pitch.

    The breath is noise the pipe has shaped, in time with the tone. It is a part of its own: at 0 there
    is only the tone.

    Audio-thread rules: nothing is allocated. */
class Flute
{
public:
    enum Instrument { shakuhachi, shinobue, numInstruments };

    struct Settings
    {
        int instrument = shakuhachi;
        double breath = 0.5;    // 0-1; 0.5 is the player's normal, 0 none at all
        double vibrato = 0.5;   // 0-1; the same
        double bend = 0.0;      // semitones
        double expression = 1.0;
    };

    void prepare (double sampleRate);
    void clear();

    void noteOn (int note, float velocity);
    /** A note under it that is still held comes back. */
    void noteOff (int note);
    void setPedal (bool down);
    void releaseAll();
    /** Ends the sound within a few milliseconds, without a click. */
    void fadeAll();

    /** Adds the flute to `out`. */
    void render (const Settings&, float* out, int count);
    bool isSounding() const         { return sounding; }

private:
    static constexpr int mostKeys = 16, mostPartials = 6;
    struct Key { int note = 0; float velocity = 0; };

    void play (const Key&, bool joined);
    void stop();

    double rate = 48000.0;
    std::array<Key, mostKeys> keys {};
    int numKeys = 0;
    bool blowing = false, pedal = false, sounding = false, stopping = false;
    double note = 69, velocity = 0, scoop = 0, tap = 0, puff = 0, sinceNote = 0, sinceStop = 1, cut = 1;
    double phase = 0, vibratoPhase = 0;
    std::array<double, 2> pitch {}, level {};
    double depth = 0, loudness = 1;
    int untilTuned = 0, tunedFor = -1;
    double pipeGain = 0;
    model::Noise slow, air;
    model::Drift wander, flutter;
    std::array<model::Drift, mostPartials> shimmer;
    std::array<model::Filter, 5> pipe;
    model::Filter wind;
};

} // namespace label
