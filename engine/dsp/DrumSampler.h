#pragma once

#include "dsp/DrumPlayer.h"

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** Label's drum sampler: an instrument whose notes 36 to 51 (the General MIDI drum notes) play the
    sixteen pads of the standard kit (dsp/DrumSounds). A hit plays its sound to the end however
    short the note is; the closed and pedal hi-hats stop the open one. Two automatable parameters
    for the whole kit: Level, and Tune (a hit keeps the tuning it started with).

    Tracktion has a sampler, but it allocates and takes a lock on the audio thread and has no
    choke groups; the voices here are Label's own (dsp/DrumPlayer). */
class DrumSampler final : public te::Plugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()                          { return "Drums"; }

    explicit DrumSampler (te::PluginCreationInfo);
    ~DrumSampler() override;

    juce::String getName() const override                       { return getPluginName(); }
    juce::String getPluginType() override                       { return xmlTypeName; }
    juce::String getSelectableDescription() override            { return getName(); }

    bool isSynth() override                                     { return true; }
    bool takesMidiInput() override                              { return true; }
    bool producesAudioWhenNoAudioInput() override               { return true; }
    bool noTail() override                                      { return false; }
    double getTailLength() const override                       { return tailSeconds * std::exp2 (-(double) tune->getCurrentValue() / 12.0); }
    int getNumOutputChannelsGivenInputs (int) override          { return 2; }
    BusLayout getBusses() const override                        { return BusLayout::singleStereoInOut(); }
    bool hasNameForMidiNoteNumber (int note, int midiChannel, juce::String& name) override;

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override                                {}
    void reset() override                                       { player.stopAll(); }
    void midiPanic() override                                   { player.stopAll(); }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    te::AutomatableParameter::Ptr level, tune;

private:
    juce::CachedValue<float> levelValue, tuneValue;
    juce::SmoothedValue<float> gain;
    drums::Player player;
    double kitRate = 0;     // the rate the player's kit was made for (0: none yet)
    double tailSeconds = 0; // the longest sound, untuned

    void makeKit (double newRate);
    void handle (const juce::MidiMessage&) noexcept;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
};

} // namespace label
