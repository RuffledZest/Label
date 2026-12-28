#pragma once

#include "dsp/ModelParts.h"

#include <array>
#include <vector>

namespace label
{

/** Plucked strings, calculated (no recordings): koto, shamisen and biwa. Each note is a string: a loop
    one period long that loses a little each time round, the high notes of it most, started by a short
    noise (the plectrum) and heard through the instrument's body.

    Audio-thread rules: prepare() allocates; nothing else does. */
class PluckedStrings
{
public:
    enum Instrument { koto, shamisen, biwa, numInstruments };

    struct Settings
    {
        int instrument = koto;
        double buzz = 0.0;      // 0-1: how much the string rattles on the bridge or the neck (sawari); 0.5 is the player's normal
        double ring = 0.5;      // 0-1: how long it rings; 0.5 is the instrument's own
        double bend = 0.0;      // semitones
    };

    void prepare (double sampleRate);
    /** Forgets everything at once. */
    void clear();

    void noteOn (const Settings&, int note, float velocity);
    void noteOff (int note);
    /** The sustain pedal: strings let go of while it is down ring on. */
    void setPedal (bool down);
    void releaseAll();
    /** Ends every string within a few milliseconds, without a click. */
    void fadeAll();

    /** Adds the strings to `out`. */
    void render (const Settings&, float* out, int count);

    int numSounding() const;
    /** The longest a string rings after its note ends, in seconds. */
    static double ringSeconds (const Settings&);

    static constexpr int mostVoices = 32, mostRinging = 24;

private:
    struct Voice
    {
        bool on = false, held = false, pedalled = false, fading = false;
        int instrument = koto, note = 0;
        juce::uint32 age = 0;
        double velocity = 0, level = 1, release = 1, bodyGain = 1, damping = 0, loss = 0, frequency = 0, bent = 1.0e9;
        std::vector<double> line;           // what the string did, one period and a bit
        int at = 0, delay = 0;
        std::array<double, 6> loop {};
        std::vector<double> pluck;          // what sets it going
        int pluckLength = 0, played = 0;
        double envelope = 0, quiet = 0;
        std::array<model::Filter, 3> body;
        std::array<double, 3> bodyMix {};
        model::Filter buzzLow, buzzHigh, strike, strikeTop;
        model::Noise noise;
    };

    void start (Voice&, const Settings&, int note, double velocity, double bodyGain);
    void tune (Voice&, double bend);
    double next (Voice&, const Settings&);
    void letGo (Voice&);
    static const std::array<std::array<float, 33>, numInstruments>& bodyGains();

    std::vector<Voice> voices;
    std::array<juce::uint32, 128> plucks {};    // how often each note was played: no two plucks are quite alike
    juce::uint32 clock = 0;
    double rate = 48000.0;
    bool pedal = false;
};

} // namespace label
