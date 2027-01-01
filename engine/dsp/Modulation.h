#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <array>

namespace label
{

namespace te = tracktion::engine;

/** Label's Chorus and Phaser (mixing step 6), with automatable parameters, so Label's effect editor,
    automation lanes, presets and A/B all work with them. The Phaser is JUCE's dsp::Phaser. The Chorus
    was JUCE's dsp::Chorus, which moves both channels together; it works the same way, and can move
    them apart. (Tracktion's own chorus and phaser keep their settings outside automatable
    parameters, so Label didn't offer them.)

    Plain terms:
    - a chorus plays the sound again a few milliseconds late, the delay gently wobbling, mixed
      with the original: it thickens it (as several players would). With Width the right
      channel's wobble runs behind the left's (half a turn at 100%), which widens the sound;
    - a phaser sweeps notches up and down the spectrum: the "whooshing" of a jet or a swirling
      guitar.
    Rate is how fast the wobble or sweep goes; Depth how far; Feedback feeds some of the result
    back in (a stronger, more resonant effect); Mix how much of it is heard.

    Audio-thread rules: the JUCE processor allocates in initialise(); applyToBuffer() only sets
    its parameters (plain arithmetic) and processes. */
class ModulationPlugin : public te::Plugin
{
public:
    /** One parameter: its id, name, range, default and how it reads. */
    struct Param
    {
        const char* id;
        const char* name;
        juce::NormalisableRange<float> range;
        float byDefault;
        std::function<juce::String (float)> text;
    };

    ModulationPlugin (te::PluginCreationInfo, const std::vector<Param>&);
    ~ModulationPlugin() override;

    juce::String getSelectableDescription() override        { return getName(); }
    BusLayout getBusses() const override                    { return BusLayout::singlePassThrough(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override {}
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    /** The parameter's current value (follows automation). */
    float valueOf (int index) const { return params[(size_t) index]->getCurrentValue(); }

protected:
    /** Prepare the processor (allocates). */
    virtual void prepareProcessor (const juce::dsp::ProcessSpec&) = 0;
    /** Give the processor the parameters' current values (valueOf): before every block, and
        once after preparing, before the reset, so a render starts from these settings and not
        from whatever played before (JUCE's processors glide to new values from the old ones). */
    virtual void applyParameters() {}
    virtual void resetProcessor() = 0;
    /** Process a block in place (never longer than the prepared block size). */
    virtual void process (juce::dsp::ProcessContextReplacing<float>&) = 0;

    /** A sidechain key's left (0) or right (1) channel, lined up with the block process() has,
        or nullptr when no key is coming in. An effect with a key input lists two more input
        channels in getChannelNames(); Tracktion then puts the key track's sound there (daw/
        Sidechain). */
    const float* keyChannel (int channel) const noexcept  { return key[(size_t) channel]; }

    static constexpr int maxChannels = 2;

private:
    std::vector<te::AutomatableParameter::Ptr> params;
    std::vector<std::unique_ptr<juce::CachedValue<float>>> values;
    std::array<const float*, maxChannels> key {};
    int preparedBlock = 512;

    void reset() override { resetProcessor(); }
};

class ChorusEffect final : public ModulationPlugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Chorus"; }
    explicit ChorusEffect (te::PluginCreationInfo);
    ~ChorusEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }

private:
    /** How far the wobble moves the delay, either way, at full Depth. */
    static constexpr float maxWobbleMs = 10.0f;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delay;
    juce::dsp::DryWetMixer<float> dryWet;
    juce::dsp::Phase<float> phase;
    /** They glide to new values, so turning a knob or automating it doesn't click. Width in half turns. */
    juce::SmoothedValue<float> rate, depth, width, delayMs;
    std::array<juce::SmoothedValue<float>, maxChannels> feedback;
    std::array<float, maxChannels> fedBack {};
    juce::AudioBuffer<float> delays;            // each channel's delay in samples, per sample of a block
    double sampleRate = 44100.0;
    void prepareProcessor (const juce::dsp::ProcessSpec& spec) override;
    void applyParameters() override;
    void resetProcessor() override;
    void process (juce::dsp::ProcessContextReplacing<float>&) override;
};

class PhaserEffect final : public ModulationPlugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()  { return "Phaser"; }
    explicit PhaserEffect (te::PluginCreationInfo);
    ~PhaserEffect() override;

    juce::String getName() const override  { return getPluginName(); }
    juce::String getPluginType() override  { return xmlTypeName; }

private:
    juce::dsp::Phaser<float> phaser;
    void prepareProcessor (const juce::dsp::ProcessSpec& spec) override  { phaser.prepare (spec); }
    void applyParameters() override;
    void resetProcessor() override                                         { phaser.reset(); }
    void process (juce::dsp::ProcessContextReplacing<float>& context) override { phaser.process (context); }
};

} // namespace label
