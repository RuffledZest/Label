#pragma once

#include "dsp/PlayedLevel.h"
#include "dsp/DrumPads.h"
#include "dsp/DrumPlayer.h"

#include <tracktion_engine/tracktion_engine.h>

#include <algorithm>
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
    static const juce::Identifier kitProperty;                  // which of drums::kits(); absent: the standard one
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
    double getTailLength() const override                       { return *std::max_element (rings.begin(), rings.end()) * tuneStretch(); }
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
    /** How long a hit on this note rings, as the kit is tuned now; 0 for one that ends with its note. */
    double ringSeconds (int note) const;
    /** The rate its sounds are kept at. */
    double soundRate() const                                    { return kitRate > 0 ? kitRate : 48000.0; }
    /** A pad file's sound, read (at `rate`) on another thread, for setPads() to find. */
    void offer (const juce::String& file, std::shared_ptr<const drums::Sample>, double rate);
    /** Changes the pads in the song; the sound follows on the message loop's next turn. */
    void setPads (const drums::Pads&, juce::UndoManager*);
    /** Which kit's sounds the pads without a file play. Changing it leaves the pads' own files and
        settings as they are. */
    juce::String kit() const                                    { return state[kitProperty].toString(); }
    void setKit (const juce::String& id, juce::UndoManager*);
    /** Looks again for the files that were missing (one of them is back). */
    void readFilesAgain()                                       { triggerAsyncUpdate(); }
    /** True if the pad's file isn't there: the pad is silent. */
    bool isMissing (const drums::PadSettings&) const;
    using te::Plugin::isMissing;

    te::AutomatableParameter::Ptr level, tune;

private:
    juce::CachedValue<float> levelValue, tuneValue;
    juce::SmoothedValue<float> gain;
    PlayedLevel played;
    drums::Player player;
    double kitRate = 0;     // the rate the player's kit was made for (0: none yet)
    std::map<juce::String, std::shared_ptr<const drums::Sample>> files; // the kit's sounds, at kitRate
    std::array<double, drums::numPads> rings {}; // how long each pad's hit rings, before the kit's Tune

    double tuneStretch() const                                  { return std::exp2 (-(double) tune->getCurrentValue() / 12.0); }
    void makeKit (double newRate);
    void readFiles (const drums::Pads&, double newRate);
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void handleAsyncUpdate() override                           { if (kitRate > 0) makeKit (kitRate); }
    void handle (const juce::MidiMessage&) noexcept;
};

} // namespace label
