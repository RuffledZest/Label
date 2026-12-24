#include "daw/Channel.h"
#include "daw/Effects.h"

namespace label::channel
{

ChannelInputPlugin* inputOf (te::AudioTrack& track)
{
    return track.pluginList.findFirstPluginOfType<ChannelInputPlugin>();
}

int inputIndex (te::AudioTrack& track)
{
    // After the instrument (which has any MIDI effects before it), or a bus's return.
    for (int i = track.pluginList.size(); --i >= 0;)
        if (auto* p = track.pluginList[i]; p->isSynth() || effects::isMidi (*p) || dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr)
            return i + 1;

    return 0;
}

ChannelInputPlugin* ensureInput (te::AudioTrack& track, float initialTrimDb)
{
    if (auto* existing = inputOf (track))
        return existing;

    auto plugin = track.edit.getPluginCache().createNewPlugin (ChannelInputPlugin::xmlTypeName, {});

    if (plugin == nullptr)
        return nullptr;

    // The value goes in before the plugin joins the song, so the step that adds it carries it.
    // The parameter copies its attached value only when it is made: tell it about the new one.
    if (auto* input = dynamic_cast<ChannelInputPlugin*> (plugin.get()))
    {
        input->trimDb.setValue (juce::jlimit (ChannelInputPlugin::minTrimDb, ChannelInputPlugin::maxTrimDb, initialTrimDb), nullptr);
        input->trimParam->updateFromAttachedValue();
    }

    // Recorded in the edit's undo history, in whatever step is open: the caller opens the step
    // its change goes into, so one undo takes both away.
    track.pluginList.insertPlugin (plugin, inputIndex (track), nullptr);
    return inputOf (track);
}

float trimDbOf (te::AudioTrack& track)
{
    auto* input = inputOf (track);
    return input != nullptr ? input->trimParam->getCurrentValue() : 0.0f;
}

bool isInverted (te::AudioTrack& track)
{
    auto* input = inputOf (track);
    return input != nullptr && input->invert.get();
}

void setInverted (te::AudioTrack& track, bool on, juce::UndoManager* um)
{
    if (! on && inputOf (track) == nullptr)
        return;

    if (auto* input = ensureInput (track))
        input->invert.setValue (on, um);
}

namespace
{
    te::VolumeAndPanPlugin* faderOf (te::AuxSendPlugin& send)
    {
        auto* list = send.getOwnerList();
        return list != nullptr ? list->findFirstPluginOfType<te::VolumeAndPanPlugin>() : nullptr;
    }
}

bool isPreFader (te::AuxSendPlugin& send)
{
    auto* list = send.getOwnerList();
    auto* fader = faderOf (send);
    return list != nullptr && fader != nullptr && list->indexOf (&send) < list->indexOf (fader);
}

void setPreFader (te::AuxSendPlugin& send, bool pre, juce::UndoManager* um)
{
    auto* fader = faderOf (send);

    if (fader == nullptr || isPreFader (send) == pre)
        return;

    // Plugins are children of the track's state among its other children: move the send's
    // state next to the fader's. moveChild's index is where the child ends up.
    auto parent = send.state.getParent();
    const auto from = parent.indexOf (send.state);
    const auto faderAt = parent.indexOf (fader->state);

    if (from < 0 || faderAt < 0)
        return;

    const auto to = pre ? (from < faderAt ? faderAt - 1 : faderAt)
                        : (from < faderAt ? faderAt : faderAt + 1);
    parent.moveChild (from, to, um);
}

} // namespace label::channel
