#pragma once

#include "dsp/PlayedLevel.h"
#include "dsp/SamplePlayer.h"

#include <tracktion_engine/tracktion_engine.h>

#include <algorithm>

namespace label
{

namespace te = tracktion::engine;

namespace sampler
{
/** The sampler's sound as a song keeps it: one property of the plugin, "sound", a JSON object naming
    only what differs from the defaults ({ "file": "audio/Vox.wav", "root": 57, "start": 0.2 }). One
    property, so undo, presets and A/B treat it like any other setting. Times are seconds of the file. */
struct Settings
{
    juce::String name;                      // shown over the waveform
    juce::String file;                      // "audio/x.wav" inside the song (or a full path); empty: no sound yet
    double length = 0;                      // of the file (as much as is used), for drawing it
    int root = 60;                          // the note that plays it as recorded
    double start = 0, end = 0;              // end 0: the file's end
    bool loop = false;                      // goes round between these while a note is held
    double loopStart = 0, loopEnd = 0;      // loopEnd 0: where the sound ends
    bool oneShot = false;                   // plays to its end however short the note is

    bool operator== (const Settings&) const;
};

/** What a "sound" property says; anything missing, damaged or out of range is the default. */
Settings settingsFrom (const juce::String& property);
/** The property for these settings; empty for the defaults. */
juce::String toProperty (const Settings&);
/** Where the file is, for a song in `bundle`. */
juce::File fileOf (const Settings&, const juce::File& bundle);

/** The same with its times in order: inside the file, the end after the start, the loop between them. */
Settings inOrder (Settings);

/** Settings for a file just loaded: its root note and loop if the file names them (a WAV's "smpl"
    chunk, as sample libraries write), else the whole file on middle C. */
Settings settingsFor (juce::AudioFormatManager&, const juce::File&);
}

/** Label's sampler: an instrument that plays one recording over the keyboard (dsp/SamplePlayer),
    faster for higher notes, with an attack-decay-sustain-release envelope. It is silent until it is
    given a file. Everything but the recording is an automatable parameter. */
class Sampler final : public te::Plugin, private juce::AsyncUpdater
{
public:
    static const char* xmlTypeName;
    static const juce::Identifier soundProperty;                // see sampler::Settings
    static const char* getPluginName()                          { return "Sampler"; }

    explicit Sampler (te::PluginCreationInfo);
    ~Sampler() override;

    juce::String getName() const override                       { return getPluginName(); }
    juce::String getPluginType() override                       { return xmlTypeName; }
    juce::String getSelectableDescription() override            { return getName(); }

    bool isSynth() override                                     { return true; }
    bool takesMidiInput() override                              { return true; }
    bool producesAudioWhenNoAudioInput() override               { return true; }
    bool noTail() override                                      { return false; }
    double getTailLength() const override;
    int getNumOutputChannelsGivenInputs (int) override          { return 2; }
    BusLayout getBusses() const override                        { return BusLayout::singleStereoInOut(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override                                {}
    void reset() override                                       { player.stopAll(); }
    void midiPanic() override                                   { player.stopAll(); }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    sampler::Settings sound() const                             { return sampler::settingsFrom (state[soundProperty].toString()); }
    /** Changes the sound in the song; what is heard follows on the message loop's next turn. */
    void setSound (const sampler::Settings&, juce::UndoManager*);
    /** Looks again for its file, if it was missing (it is back). */
    void readFilesAgain()                                       { triggerAsyncUpdate(); }
    /** The file's sound, read (at `rate`) on another thread, for setSound() to find. */
    void offer (const juce::String& file, std::shared_ptr<const drums::Sample>, double rate);
    /** The rate its sound is kept at. */
    double soundRate() const                                    { return madeFor > 0 ? madeFor : 48000.0; }
    /** The folder of the song this is in. */
    juce::File bundle() const;
    /** True if the file isn't there: the sampler is silent. */
    bool fileMissing() const;
    /** How long a note held for `held` seconds sounds from its start, as tuned now: a one-shot to
        its end, others until they have been let go of and faded (or the recording is over). */
    double ringSeconds (int note, double held = 0) const;

    te::AutomatableParameter::Ptr level, tune, attack, decay, sustain, release;

private:
    std::vector<std::pair<te::AutomatableParameter::Ptr*, std::unique_ptr<juce::CachedValue<float>>>> values;
    juce::SmoothedValue<float> gain;
    PlayedLevel played;
    sampler::Player player;
    double madeFor = 0;                             // the rate the player's sound was made for (0: none yet)
    juce::String cachedFile;
    std::shared_ptr<const drums::Sample> cached;    // cachedFile at madeFor

    te::AutomatableParameter::Ptr add (te::AutomatableParameter::Ptr& target, const char* id, const juce::String& name, juce::NormalisableRange<float>, float initial, const char* unit);
    void makeSound (double newRate);
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void handleAsyncUpdate() override               { if (madeFor > 0) makeSound (madeFor); }
    void handle (const juce::MidiMessage&) noexcept;
};

} // namespace label
