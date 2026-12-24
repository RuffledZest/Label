#include "daw/Outputs.h"
#include "daw/Folders.h"
#include "daw/Sends.h"
#include "daw/Sidechain.h"

namespace label::outputs
{

namespace
{
    const juce::Identifier busProperty ("labelOutputBus");

    /** Tracktion's own setting, which it reads as the state changes. Not in the undo history: it
        follows from busProperty, which is. */
    void tell (te::AudioTrack& track, const juce::String& name)
    {
        auto device = track.state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE);
        if (device.isValid())
            device.setProperty (te::IDs::name, name, nullptr);
    }
}

int savedBusOf (te::AudioTrack& track)
{
    return track.state.getProperty (busProperty, -1);
}

void setSavedBus (te::AudioTrack& track, int busNumber, juce::UndoManager* um)
{
    if (busNumber >= 0 && busNumber < sends::maxBuses)
        track.state.setProperty (busProperty, busNumber, um);
    else
        track.state.removeProperty (busProperty, um);
}

te::AudioTrack* busOf (te::AudioTrack& track)
{
    const auto number = savedBusOf (track);
    if (number < 0)
        return nullptr;
    if (auto* folder = folders::folderOf (track); folder != nullptr && ! folders::isVca (*folder))
        return nullptr;
    auto* bus = sends::findBus (track.edit, number);
    return bus != &track ? bus : nullptr;
}

juce::Array<te::AudioTrack*> busesAfter (te::AudioTrack& track)
{
    juce::Array<te::AudioTrack*> buses;
    for (auto* bus = busOf (track); bus != nullptr && ! buses.contains (bus); bus = busOf (*bus))
        buses.add (bus);
    return buses;
}

juce::String check (te::AudioTrack& track, te::AudioTrack& bus)
{
    if (! sends::isBus (bus))
        return "A track can only play into a bus.";
    if (&track == &bus)
        return "A bus can't play into itself.";
    if (auto* folder = folders::folderOf (track); folder != nullptr && ! folders::isVca (*folder))
        return "A track in a folder plays into the folder: take it out first.";
    if (busesAfter (bus).contains (&track))
        return bus.getName() + " already plays into " + track.getName() + ".";
    if (sidechain::reaches (bus, track))
        return track.getName() + " can't play into " + bus.getName() + ": " + bus.getName() + "'s sound already reaches it through a sidechain key.";
    return {};
}

void set (te::AudioTrack& track, te::AudioTrack* bus)
{
    setSavedBus (track, bus != nullptr ? sends::busNumberOf (*bus) : -1, &track.edit.getUndoManager());
    sync (track.edit);
}

void sync (te::Edit& edit)
{
    const auto tracks = te::getAudioTracks (edit);

    // What plays into the wrong place leaves it first: Tracktion refuses a destination that still
    // plays into the track, so turning two buses round would leave one of them silent.
    for (auto* track : tracks)
        if (auto* now = track->getOutput().getDestinationTrack(); now != nullptr && now != busOf (*track))
            tell (*track, te::DeviceManager::getDefaultAudioOutDeviceName (false));

    for (auto* track : tracks)
    {
        auto* wanted = busOf (*track);
        auto* now = track->getOutput().getDestinationTrack();

        if (wanted == nullptr)
            continue;

        const auto name = "track " + juce::String (wanted->getAudioTrackNumber());
        const auto device = track->state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE);
        if (now == wanted && device[te::IDs::name].toString() == name)
            continue;
        if (device[te::IDs::name].toString() == name)
            tell (*track, {}); // the same place, another track there now: only a change is read
        tell (*track, name);
    }
}

juce::Array<te::AudioTrack*> tracksInto (te::AudioTrack& bus)
{
    juce::Array<te::AudioTrack*> found;
    for (auto* track : te::getAudioTracks (bus.edit))
        if (track != &bus && busOf (*track) == &bus)
            found.add (track);
    return found;
}

void forgetBus (te::Edit& edit, int busNumber)
{
    for (auto* track : te::getAudioTracks (edit))
        if (savedBusOf (*track) == busNumber)
            setSavedBus (*track, -1, &edit.getUndoManager());
    sync (edit);
}

void stripFrom (juce::ValueTree trackState)
{
    trackState.removeProperty (busProperty, nullptr);
    if (auto device = trackState.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE); device.isValid())
        device.setProperty (te::IDs::name, te::DeviceManager::getDefaultAudioOutDeviceName (false), nullptr);
}

} // namespace label::outputs
