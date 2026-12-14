#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** The start of a channel strip: input trim and phase (polarity) invert.

    Sits before a track's inserts (after its instrument or voice, or a bus's return), so the
    inserts, the fader and pre-fader sends all hear the trimmed signal. It isn't a user plugin:
    the strip shows its two controls in its header (daw/Channel).

    Trim is a parameter (it can have a lane); invert is a switch. Both move smoothly over one
    block, so changing them while playing doesn't click.

    Audio-thread rules: applyToBuffer() never allocates, locks or does I/O.
*/
class ChannelInputPlugin final : public te::Plugin
{
public:
    static const char* xmlTypeName;
    static const char* getPluginName()      { return "Channel Input"; }

    explicit ChannelInputPlugin (te::PluginCreationInfo);
    ~ChannelInputPlugin() override;

    juce::String getName() const override                   { return getPluginName(); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getSelectableDescription() override        { return getName(); }
    BusLayout getBusses() const override                    { return BusLayout::singlePassThrough(); }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override {}
    void reset() override;
    void applyToBuffer (const te::PluginRenderContext&) override;
    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    static constexpr float minTrimDb = -24.0f, maxTrimDb = 24.0f;

    te::AutomatableParameter::Ptr trimParam;
    juce::CachedValue<float> trimDb;
    juce::CachedValue<bool> invert;

private:
    float lastGain = 1.0f; // the signed gain the previous block ended on
};

} // namespace label
