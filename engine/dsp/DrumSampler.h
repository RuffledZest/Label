#pragma once

#include "dsp/DrumPads.h"
#include "dsp/DrumPlayer.h"

#include <tracktion_engine/tracktion_engine.h>

#include <map>

namespace label
{

namespace te = tracktion::engine;

/** Label's drum sampler: an instrument whose notes 36 to 51 (the General MIDI drum notes) play the
    sixteen pads (dsp/DrumPads): the standard kit's sounds (dsp/DrumSounds) until a pad is given a
    file of the user's. A hit plays its sound to the end however short the note is, unless its pad
    is a held one; pads of one choke group stop each other (the hi-hats). Two automatable parameters
    for the whole kit: Level, and Tune (a hit keeps the tuning it started with).

    Tracktion has a sampler, but it allocates and takes a lock on the audio thread and has no
    choke groups; the voices here are Label's own (dsp/DrumPlayer). */
class DrumSampler final : public te::Plugin, private juce::AsyncUpdater
{
public:
    static const char* xmlTypeName;
    static const juce::Identifier padsProperty;                 // see dsp/DrumPads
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

    drums::Pads pads() const                                    { return drums::padsFrom (state[padsProperty].toString()); }
    /** The folder of the song this is in. */
    juce::File bundle() const                                   { return bundleOf (edit); }
    static juce::File bundleOf (te::Edit&);
    /** Changes the pads in the song; the sound follows on the message loop's next turn. */
    void setPads (const drums::Pads&, juce::UndoManager*);
    /** True if the pad's file isn't there: the pad is silent. */
    bool isMissing (const drums::PadSettings&) const;
    using te::Plugin::isMissing;

    te::AutomatableParameter::Ptr level, tune;

private:
    juce::CachedValue<float> levelValue, tuneValue;
    juce::SmoothedValue<float> gain;
    drums::Player player;
    double kitRate = 0;     // the rate the player's kit was made for (0: none yet)
    std::map<juce::String, std::shared_ptr<const drums::Sample>> files; // the kit's sounds, at kitRate
    double tailSeconds = 0; // the longest sound, before the kit's Tune

    void makeKit (double newRate);
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void handleAsyncUpdate() override                           { if (kitRate > 0) makeKit (kitRate); }
    void handle (const juce::MidiMessage&) noexcept;
};

} // namespace label
