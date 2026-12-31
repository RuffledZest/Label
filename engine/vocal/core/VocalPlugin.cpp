#include "vocal/core/VocalPlugin.h"
#include "vocal/core/VocalScore.h"

namespace label
{

const char* VocalPlugin::xmlTypeName = "labelVocal";

namespace
{
    const juce::Identifier voiceProperty ("voice");
    const juce::Identifier speakerProperty ("speaker");
    const juce::Identifier expressionProperty ("expression");
    const juce::Identifier languageProperty ("language");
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

    // Playing or exporting: the rendered voice for this stretch of the song.
    // Stopped: only a note being auditioned in the editor.
    if (fc.isPlaying || fc.isRendering)
        renderer.render (fc.editTime.getStart().inSeconds(), sampleRate.load(), *fc.destBuffer, fc.bufferStartSample, fc.bufferNumSamples);
    else
        renderer.renderAudition (sampleRate.load(), *fc.destBuffer, fc.bufferStartSample, fc.bufferNumSamples);

    // Notes played live (the track is selected or armed for MIDI): a tone stands in for the voice,
    // which can't sing a note before it's rendered. Only messages from the MIDI inputs: the
    // track's own clips reach this plugin as MIDI too, and the voice sings those. Never in an
    // export.
    if (fc.isRendering)
        return;

    if (fc.bufferForMidiMessages != nullptr)
    {
        for (auto& m : *fc.bufferForMidiMessages)
        {
            if (! vocal::LiveTone::isLiveSource (m.mpeSourceID))
                continue;

            if (m.isNoteOn())
                liveTone.noteOn (m.getNoteNumber(), m.getFloatVelocity());
            else if (m.isNoteOff())
                liveTone.noteOff (m.getNoteNumber());
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                liveTone.allNotesOff();
        }
    }

    liveTone.render (*fc.destBuffer, fc.bufferStartSample, fc.bufferNumSamples, sampleRate.load());
    liveSounding.store (liveTone.sounding());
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

juce::String VocalPlugin::getVoicePath() const
{
    return state.getProperty (voiceProperty).toString();
}

void VocalPlugin::setVoicePath (const juce::String& path, juce::UndoManager* um)
{
    state.setProperty (voiceProperty, path, um);
}

juce::String VocalPlugin::getSpeaker() const
{
    return state.getProperty (speakerProperty).toString();
}

void VocalPlugin::setSpeaker (const juce::String& speaker, juce::UndoManager* um)
{
    if (speaker.isEmpty())
        state.removeProperty (speakerProperty, um);
    else
        state.setProperty (speakerProperty, speaker, um);
}

juce::String VocalPlugin::getLanguage() const
{
    return vocal::languageCode (state.getProperty (languageProperty).toString());
}

void VocalPlugin::setLanguage (const juce::String& language, juce::UndoManager* um)
{
    state.setProperty (languageProperty, vocal::languageCode (language), um);
}

float VocalPlugin::getExpressionStrength() const
{
    return juce::jlimit (0.0f, 2.0f, (float) state.getProperty (expressionProperty, 1.0f));
}

void VocalPlugin::setExpressionStrength (float strength, juce::UndoManager* um)
{
    state.setProperty (expressionProperty, juce::jlimit (0.0f, 2.0f, strength), um);
}

} // namespace label
