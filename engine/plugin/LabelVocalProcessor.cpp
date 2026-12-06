#include "plugin/LabelVocalProcessor.h"

namespace label::plugin
{

LabelVocalProcessor::LabelVocalProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

void LabelVocalProcessor::prepareToPlay (double, int) {}

bool LabelVocalProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void LabelVocalProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Audio thread: no allocation, no locks, no file I/O (CLAUDE.md).
    juce::ScopedNoDenormals noDenormals;
    midi.clear(); // notes come from the plugin's own editor, not the host's MIDI

    double seconds = -1.0;
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
            if (const auto t = position->getTimeInSeconds())
                seconds = *t;
    hostSeconds.store (seconds);

    buffer.clear();
}

juce::AudioProcessorEditor* LabelVocalProcessor::createEditor()
{
    // A placeholder until step 4 puts Label's Vocal Editor in the plugin window.
    return new juce::GenericAudioProcessorEditor (*this);
}

void LabelVocalProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    juce::ValueTree state ("LabelVocal");
    state.setProperty ("version", stateVersion, nullptr);
    juce::MemoryOutputStream out (destination, false);
    state.writeToStream (out);
}

void LabelVocalProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto state = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! state.hasType ("LabelVocal"))
        return; // not ours (or damaged): keep the defaults
    // Versions above stateVersion come from a newer Label; migrations land with format changes.
}

} // namespace label::plugin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new label::plugin::LabelVocalProcessor();
}
