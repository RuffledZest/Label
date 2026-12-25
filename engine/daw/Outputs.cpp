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

    /** The summing folder a track plays through, or null. */
    te::FolderTrack* playsThrough (te::Track& track)
    {
        auto* folder = folders::folderOf (track);
        return folder != nullptr && ! folders::isVca (*folder) ? folder : nullptr;
    }

    /** Where Tracktion is told a track plays. It has no setting for a folder: the folder plays where
        the first track in it is set to, so its tracks all get the folder's bus. */
    te::AudioTrack* destinationOf (te::AudioTrack& track)
    {
        auto* folder = playsThrough (track);
        return folder != nullptr ? busOf (*folder) : busOf (track);
    }

    juce::String nameOf (te::Track& track)
    {
        auto* folder = dynamic_cast<te::FolderTrack*> (&track);
        return folder != nullptr ? folders::nameOf (*folder) : track.getName();
    }
}

int savedBusOf (te::Track& track)
{
    return track.state.getProperty (busProperty, -1);
}

void setSavedBus (te::Track& track, int busNumber, juce::UndoManager* um)
{
    if (busNumber >= 0 && busNumber < sends::maxBuses)
        track.state.setProperty (busProperty, busNumber, um);
    else
        track.state.removeProperty (busProperty, um);
}

te::AudioTrack* busOf (te::Track& track)
{
    const auto number = savedBusOf (track);
    if (number < 0)
        return nullptr;
    if (playsThrough (track) != nullptr)
        return nullptr;
    if (auto* folder = dynamic_cast<te::FolderTrack*> (&track); folder != nullptr && folders::isVca (*folder))
        return nullptr; // no sound goes through it
    auto* bus = sends::findBus (track.edit, number);
    return bus != &track ? bus : nullptr;
}

juce::Array<te::AudioTrack*> busesAfter (te::Track& track)
{
    juce::Array<te::AudioTrack*> buses;
    auto* folder = playsThrough (track);
    for (auto* bus = folder != nullptr ? busOf (*folder) : busOf (track); bus != nullptr && ! buses.contains (bus); bus = busOf (*bus))
        buses.add (bus);
    return buses;
}

bool reachedFrom (te::AudioTrack& bus, te::Track& track)
{
    if (auto* audio = dynamic_cast<te::AudioTrack*> (&track))
        return sidechain::reaches (bus, *audio);
    if (auto* folder = dynamic_cast<te::FolderTrack*> (&track))
        for (auto* inside : folders::tracksIn (*folder))
            if (reachedFrom (bus, *inside))
                return true;
    return false;
}

juce::String check (te::Track& track, te::AudioTrack& bus)
{
    if (! sends::isBus (bus))
        return "A track can only play into a bus.";
    if (&track == &bus)
        return "A bus can't play into itself.";
    if (playsThrough (track) != nullptr)
        return "A track in a folder plays into the folder: take it out first.";
    if (busesAfter (bus).contains (dynamic_cast<te::AudioTrack*> (&track)))
        return bus.getName() + " already plays into " + track.getName() + ".";
    if (reachedFrom (bus, track))
        return nameOf (track) + " can't play into " + bus.getName() + ": " + bus.getName() + "'s sound already reaches it through a sidechain key.";
    return {};
}

void set (te::Track& track, te::AudioTrack* bus)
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
        if (auto* now = track->getOutput().getDestinationTrack(); now != nullptr && now != destinationOf (*track))
            tell (*track, te::DeviceManager::getDefaultAudioOutDeviceName (false));

    for (auto* track : tracks)
    {
        auto* wanted = destinationOf (*track);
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

void forgetBus (te::Edit& edit, int busNumber)
{
    for (auto* track : folders::tracksInOrder (edit))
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
