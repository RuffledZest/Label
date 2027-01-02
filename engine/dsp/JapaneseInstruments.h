#pragma once

#include "dsp/Flutes.h"
#include "dsp/PlayedLevel.h"
#include "dsp/PluckedStrings.h"

#include <tracktion_engine/tracktion_engine.h>

#include <atomic>

namespace label
{

namespace te = tracktion::engine;

/** What Label's modelled Japanese instruments have in common: which one it is (a property of the
    song's), Level and Room, the notes of a block handed on at their own frame, pitch bend (two
    semitones each way) and the pedal. */
class ModelledInstrument : public te::Plugin
{
public:
    static const juce::Identifier instrumentProperty;   // "koto", "shakuhachi"...: kept as written, known or not

    juce::String getName() const override                       { return nameNow(); }
    juce::String getSelectableDescription() override            { return getName(); }

    bool isSynth() override                                     { return true; }
    bool takesMidiInput() override                              { return true; }
    bool producesAudioWhenNoAudioInput() override               { return true; }
    bool noTail() override                                      { return false; }
    int getNumOutputChannelsGivenInputs (int) override          { return 2; }
    BusLayout getBusses() const override                        { return BusLayout::singleStereoInOut(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override                                {}
    void reset() override                                       { forget = true; }
    void midiPanic() override                                   { forget = true; }
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    void setInstrument (const juce::String& id, juce::UndoManager*);

    te::AutomatableParameter::Ptr level, room;

protected:
    struct Known { const char* id; const char* name; };

    ModelledInstrument (te::PluginCreationInfo, std::vector<Known>, float normalRoom);
    ~ModelledInstrument() override;

    /** A knob from 0 to 100%. */
    te::AutomatableParameter::Ptr addShare (juce::CachedValue<float>&, const char* id, const char* name, float normal);
    int instrument() const                                      { return which.load (std::memory_order_relaxed); }
    double roomTail() const                                     { return room->getCurrentValue() > 0.0f ? 1.6 : 0.0; }

    virtual void prepareModel (double sampleRate) = 0;
    virtual void clearModel() = 0;
    virtual void fadeModel() = 0;
    virtual void handleNote (const juce::MidiMessage&) = 0;     // notes, the pedal and all notes off
    virtual void renderModel (float* out, int count) = 0;       // adds to silence
    virtual float modelGain() const = 0;

    double bend = 0, wheel = 0, expression = 1;                 // as the notes last said

private:
    juce::String nameNow() const;
    void readInstrument();
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void render (float* out, int count);

    const std::vector<Known> known;
    std::atomic<int> which { 0 };
    std::atomic<bool> forget { false };
    juce::CachedValue<float> levelValue, roomValue;
    juce::SmoothedValue<float> gain;
    PlayedLevel played;
    juce::Reverb reverb;
    std::vector<float> dry;
    double sampleRate = 44100.0;
    float roomNow = -1.0f;
};

/** Koto, shamisen and biwa (dsp/PluckedStrings). */
class PluckedInstrument final : public ModelledInstrument
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()                          { return "Plucked Strings"; }
    explicit PluckedInstrument (te::PluginCreationInfo);
    ~PluckedInstrument() override;
    juce::String getPluginType() override                       { return xmlTypeName; }
    double getTailLength() const override                       { return PluckedStrings::ringSeconds (settings()) + roomTail(); }
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    te::AutomatableParameter::Ptr buzz, ring;

private:
    PluckedStrings::Settings settings() const;
    void prepareModel (double rate) override                    { strings.prepare (rate); }
    void clearModel() override                                  { strings.clear(); }
    void fadeModel() override                                   { strings.fadeAll(); }
    void handleNote (const juce::MidiMessage&) override;
    void renderModel (float* out, int count) override           { strings.render (settings(), out, count); }
    float modelGain() const override                            { return (instrument() == PluckedStrings::biwa ? 0.18f : 0.27f) * (float) expression; }

    juce::CachedValue<float> buzzValue, ringValue;
    PluckedStrings strings;
};

/** Shakuhachi and shinobue (dsp/Flutes). */
class FluteInstrument final : public ModelledInstrument
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()                          { return "Flute"; }
    explicit FluteInstrument (te::PluginCreationInfo);
    ~FluteInstrument() override;
    juce::String getPluginType() override                       { return xmlTypeName; }
    double getTailLength() const override                       { return 0.6 + roomTail(); }
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    te::AutomatableParameter::Ptr breath, vibrato;

private:
    void prepareModel (double rate) override                    { flute.prepare (rate); }
    void clearModel() override                                  { flute.clear(); }
    void fadeModel() override                                   { flute.fadeAll(); }
    void handleNote (const juce::MidiMessage&) override;
    void renderModel (float* out, int count) override;
    float modelGain() const override                            { return 0.4f; }

    juce::CachedValue<float> breathValue, vibratoValue;
    Flute flute;
};

} // namespace label
