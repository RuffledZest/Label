#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <array>

namespace label
{

namespace te = tracktion::engine;

/** Plays held notes one after another, in time with the song: the notes of a chord become a
    pattern. Pure: it is given each block's place in beats and its MIDI, and gives back other MIDI,
    so a song plays, freezes and exports the same whatever the block size.

    While the song plays, its steps are the song's own (beat 0, one step, two steps...). While it is
    stopped (someone tries a chord), they start with the first key. A chord pressed just after a
    step still gets that step, or playing along would lose its first note.

    Audio-thread rules: fixed arrays; `out` needs room for its messages before the block. */
class Arpeggiator
{
public:
    enum Order { up, down, upDown, asPlayed, random, chord };

    struct Settings
    {
        double step = 0.25;   // beats
        int order = up;
        int octaves = 1;
        double gate = 0.5;    // of a step
        double swing = 0.0;   // 0 to 1: how far every second step is moved towards the next (1: half a step)
        bool hold = false;    // the chord goes on after its keys are let go, until another is played
    };

    /** A block: where it starts and how long it is, in beats and in seconds. */
    struct Block
    {
        double beat = 0.0, beats = 0.0, seconds = 0.0;
        bool playing = false;
    };

    /** Forgets its keys and what sounds, without ending it (the instrument was told to stop). */
    void reset();

    void process (const Settings&, const Block&, const te::MidiMessageArray& in, te::MidiMessageArray& out);

private:
    static constexpr int mostKeys = 32, mostOctaves = 4;

    struct Key
    {
        int note = 0, channel = 1;
        float velocity = 0.0f;
        bool down = false;
    };

    struct Sounding
    {
        int note = 0, channel = 1;
    };

    double stepBeat (const Settings&, juce::int64 index) const;
    void press (const juce::MidiMessage&, const Settings&, double beat, bool playing);
    void letGo (const juce::MidiMessage&, bool hold);
    void playStep (const Settings&, te::MidiMessageArray& out, double time);
    void endNotes (te::MidiMessageArray& out, double time);
    void remove (int index);
    bool anyDown() const;

    std::array<Key, mostKeys> keys;       // in the order they were pressed
    int numKeys = 0;
    std::array<Sounding, mostKeys> sounding;
    int numSounding = 0;

    double origin = 0.0;                  // where step 0 is: the song's start, or the first key's press
    juce::int64 nextStep = 0, lastPlayed = -1;
    juce::int64 place = 0;                // how far into the pattern
    double offBeat = 0.0;                 // when what sounds ends
    double lateBeat = -1.0;               // a chord that just missed its step is played here
    bool late = false;
    double expectedBeat = 0.0, freeBeat = 0.0, lastStepLength = 0.0;
    bool wasPlaying = false;
};

/** The arpeggiator as a plugin before a track's instrument (daw/Effects: a MIDI effect). */
class ArpeggiatorPlugin final : public te::Plugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()      { return "Arpeggiator"; }

    explicit ArpeggiatorPlugin (te::PluginCreationInfo);
    ~ArpeggiatorPlugin() override;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getSelectableDescription() override        { return getName(); }
    BusLayout getBusses() const override                    { return BusLayout::singlePassThrough(); }
    bool takesMidiInput() override                          { return true; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override {}
    void reset() override                                   { forget = true; }
    void midiPanic() override                               { forget = true; }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    /** The steps there are, slowest first: a length in quarter notes and its name. */
    struct Rate { double quarters; const char* name; };
    static const std::array<Rate, 8>& rates();

    /** A rate's step in the song's beats, which are eighths in 6/8. */
    static double stepBeats (int rate, int denominator);

private:
    te::AutomatableParameter::Ptr add (juce::CachedValue<float>&, const char* id, const char* name, juce::NormalisableRange<float>, float byDefault,
                                       std::function<juce::String (float)> text);

    juce::CachedValue<float> rate, order, octaves, gate, swing, hold;
    te::AutomatableParameter::Ptr rateParam, orderParam, octavesParam, gateParam, swingParam, holdParam;
    Arpeggiator arp;
    te::MidiMessageArray made;            // swapped with the block's messages; both keep their room between blocks
    std::unique_ptr<tracktion::tempo::Sequence::Position> position;
    double sampleRate = 44100.0;
    std::atomic<bool> forget { false };
};

} // namespace label
