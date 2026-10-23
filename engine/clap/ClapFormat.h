#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** CLAP plugins, for JUCE and so for Tracktion (neither hosts CLAP itself).

    In plain terms: ClapPluginFormat teaches JUCE's plugin machinery a new file type, the way JUCE
    already knows VST3. It finds .clap files, lists the plugins inside one (a file can hold
    several), and creates a plugin as a juce::AudioPluginInstance, which is all Tracktion and
    Label's crash isolation need: a CLAP plugin then loads, scans, plays, saves and shows its
    window through exactly the same code as a VST3, usually inside LabelPluginHost.

    The instance (ClapFormat.cpp) translates between the two worlds: JUCE's audio buffers and MIDI
    become CLAP's port buffers and events; CLAP's parameters (plain values with a range) become
    JUCE parameters (0..1); CLAP's state, latency, tail and window extensions map to the JUCE calls
    of the same purpose. Written from the CLAP headers (MIT, cmake/clap), which document the
    rules a host follows. */
namespace label::clap
{

class ClapPluginFormat final : public juce::AudioPluginFormat
{
public:
    static constexpr const char* formatName = "CLAP";

    juce::String getName() const override       { return formatName; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String& file) override;
    bool fileMightContainThisPluginType (const juce::String& file) override;
    juce::String getNameOfPluginFromIdentifier (const juce::String& file) override;
    bool pluginNeedsRescanning (const juce::PluginDescription&) override;
    bool doesPluginStillExist (const juce::PluginDescription&) override;
    bool canScanForPlugins() const override     { return true; }
    bool isTrivialToScan() const override       { return false; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool recursive, bool allowAsync) override;
    juce::FileSearchPath getDefaultLocationsToSearch() override;
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }

private:
    void createPluginInstance (const juce::PluginDescription&, double sampleRate, int blockSize,
                               PluginCreationCallback) override;
};

} // namespace label::clap
