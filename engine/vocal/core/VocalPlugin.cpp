#include "vocal/core/VocalPlugin.h"

namespace label
{

const char* VocalPlugin::xmlTypeName = "labelVocal";

namespace
{
    const juce::Identifier voiceProperty ("voice");
}

VocalPlugin::VocalPlugin (te::PluginCreationInfo info)
    : te::Plugin (info)
{
}

VocalPlugin::~VocalPlugin()
{
    notifyListenersOfDeletion();
}

void VocalPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
}

void VocalPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;

    fc.destBuffer->clear (fc.bufferStartSample, fc.bufferNumSamples);

    // Stopped: silence. Playing or exporting: the rendered voice for this stretch of the song.
    if (fc.isPlaying || fc.isRendering)
        renderer.render (fc.editTime.getStart().inSeconds(), sampleRate.load(), *fc.destBuffer, fc.bufferStartSample, fc.bufferNumSamples);
}

juce::File VocalPlugin::getVoiceFolder() const
{
    const auto path = state.getProperty (voiceProperty).toString();
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

void VocalPlugin::setVoiceFolder (const juce::File& folder, juce::UndoManager* um)
{
    state.setProperty (voiceProperty, folder.getFullPathName(), um);
}

} // namespace label
