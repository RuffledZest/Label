#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <array>
#include <atomic>

namespace label
{

namespace te = tracktion::engine;

/** Plays a whole chord for each key: one finger, and the others follow the song's key. Pure, as the
    Arpeggiator: MIDI in, other MIDI out, the same whatever the block size.

    Audio-thread rules: fixed arrays; `out` needs room for its messages before the block. */
class ChordMaker
{
public:
    /** The notes a key gives: semitones above it, or (inKey) which of the key's notes above it. */
    struct Chord
    {
        const char* name;
        bool inKey;
        int count;
        std::array<int, 3> above;
    };

    /** The chords there are, in the order songs save them: add at the end only. The piano roll's
        list has the same ones (ui/src/pianoroll/noteTools.ts, CHORDS). */
    static const std::array<Chord, 13>& chords();

    /** How a chord lies on the keyboard. `smooth` keeps its notes in the octave above the key's root,
        so the hand hardly moves from one chord to the next. */
    enum Shape { rootFirst, firstInversion, secondInversion, smooth };

    struct Settings
    {
        int chord = 0;
        int shape = smooth;
        bool bass = false;      // the key's own note an octave down as well
        double strum = 0.0;     // seconds from the first note to the last
        int root = 0;           // the song's key: 0 = C ... 11 = B
        int scale = 0xab5;      // its notes, bit n = n semitones above the root (0xab5: major)
    };

    static constexpr int mostNotes = 5;
    struct Notes
    {
        int size = 0;
        std::array<int, mostNotes> note {};
    };

    /** The chord a key plays, lowest note first. In a chord of the song's key, a key outside it plays
        as the next one down that is in it. */
    static Notes notesFor (const Settings&, int key);

    /** Forgets its keys and what sounds, without ending it (the instrument was told to stop). */
    void reset();

    /** `seconds`: how long the block is. */
    void process (const Settings&, double seconds, const te::MidiMessageArray& in, te::MidiMessageArray& out);

private:
    static constexpr int mostKeys = 32;

    struct Voice
    {
        int note = 0;
        double due = 0.0;       // seconds into the block; not played yet while waiting
        bool waiting = false;
    };

    struct Held
    {
        int key = 0, channel = 1, size = 0;
        float velocity = 0.0f;
        te::MPESourceID source;
        std::array<Voice, mostNotes> voices {};
    };

    void press (const Settings&, const te::MidiMessageWithSource&, te::MidiMessageArray& out);
    void letGo (int index, double time, te::MidiMessageArray& out);
    void start (Held&, Voice&, double time, te::MidiMessageArray& out);
    void playDue (double until, te::MidiMessageArray& out);
    int find (int key, int channel) const;

    std::array<Held, mostKeys> held;
    int numHeld = 0;
    std::array<std::array<juce::uint8, 128>, 16> sounding {};   // by how many keys: chords share notes
};

/** The chord maker as a plugin before a track's instrument (daw/Effects: a MIDI effect). */
class ChordsPlugin final : public te::Plugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()      { return "Chords"; }

    explicit ChordsPlugin (te::PluginCreationInfo);
    ~ChordsPlugin() override;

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

private:
    /** Follows the song's key (message thread) and hands it to the audio thread as one number. */
    struct SongKeyWatch final : private juce::ValueTree::Listener
    {
        explicit SongKeyWatch (te::Edit&);
        ~SongKeyWatch() override;
        std::atomic<int> rootAndScale { 0 };    // the root << 12, and the scale's twelve bits

    private:
        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
        void read();
        te::Edit& edit;
        juce::ValueTree song;
    };

    te::AutomatableParameter::Ptr add (juce::CachedValue<float>&, const char* id, const char* name, juce::NormalisableRange<float>, float byDefault,
                                       std::function<juce::String (float)> text);

    juce::CachedValue<float> chord, shape, bass, strum;
    te::AutomatableParameter::Ptr chordParam, shapeParam, bassParam, strumParam;
    SongKeyWatch songKey;
    ChordMaker maker;
    te::MidiMessageArray made;            // swapped with the block's messages; both keep their room between blocks
    double sampleRate = 44100.0;
    std::atomic<bool> forget { false };
};

} // namespace label
