#include "daw/Sends.h"

#include "daw/Instruments.h"

namespace label::sends
{

int busNumberOf (te::AudioTrack& track)
{
    if (instruments::kindOf (track) != "bus")
        return -1;

    for (auto* plugin : track.pluginList)
        if (auto* ret = dynamic_cast<te::AuxReturnPlugin*> (plugin))
            return ret->busNumber.get();

    return -1;
}

bool isBus (te::AudioTrack& track)
{
    return instruments::kindOf (track) == "bus";
}

te::AudioTrack* findBus (te::Edit& edit, int busNumber)
{
    if (busNumber < 0)
        return nullptr;

    for (auto* track : te::getAudioTracks (edit))
        if (busNumberOf (*track) == busNumber)
            return track;

    return nullptr;
}

int nextFreeBus (te::Edit& edit)
{
    for (int bus = 0; bus < maxBuses; ++bus)
        if (findBus (edit, bus) == nullptr)
            return bus;

    return -1;
}

void makeBus (te::AudioTrack& track, int busNumber)
{
    instruments::setKind (track, "bus");

    if (auto plugin = track.edit.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}))
    {
        if (auto* ret = dynamic_cast<te::AuxReturnPlugin*> (plugin.get()))
            ret->busNumber = busNumber;

        // First in the chain, so the bus's effects process what arrives.
        track.pluginList.insertPlugin (plugin, 0, nullptr);
    }
}

juce::Array<te::AuxSendPlugin*> sendsOf (te::AudioTrack& track)
{
    juce::Array<te::AuxSendPlugin*> result;

    for (auto* plugin : track.pluginList)
        if (auto* send = dynamic_cast<te::AuxSendPlugin*> (plugin))
            result.add (send);

    return result;
}

te::AuxSendPlugin* findSend (te::AudioTrack& track, int busNumber)
{
    for (auto* send : sendsOf (track))
        if (send->getBusNumber() == busNumber)
            return send;

    return nullptr;
}

te::AuxSendPlugin* addSend (te::AudioTrack& track, int busNumber, float levelDb)
{
    auto plugin = track.edit.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});
    auto* send = dynamic_cast<te::AuxSendPlugin*> (plugin.get());

    if (send == nullptr)
        return nullptr;

    send->busNumber = busNumber;
    send->setGainDb (levelDb);

    // After volume/pan (post-fader), before the level meter so the meter still ends the chain.
    int index = track.pluginList.size();

    for (int i = 0; i < track.pluginList.size(); ++i)
    {
        if (dynamic_cast<te::LevelMeterPlugin*> (track.pluginList[i]) != nullptr)
        {
            index = i;
            break;
        }
    }

    track.pluginList.insertPlugin (plugin, index, nullptr);
    return send;
}

void removeSendsTo (te::Edit& edit, int busNumber)
{
    for (auto* track : te::getAudioTracks (edit))
        for (auto* send : sendsOf (*track))
            if (send->getBusNumber() == busNumber)
                send->deleteFromParent();
}

bool feedsSoloedBus (te::AuxSendPlugin& send)
{
    auto* track = send.getOwnerTrack();
    auto* bus = findBus (send.edit, send.busNumber);
    return track != nullptr && bus != nullptr && bus != track && bus->isSolo (true) && ! track->isMuted (true);
}

void setSolo (te::Track& track, bool on)
{
    auto& edit = track.edit;
    const auto soloed = [&]
    {
        std::vector<te::EditItemID> buses;
        for (auto* t : te::getAudioTracks (edit))
            if (isBus (*t) && t->isSolo (true))
                buses.push_back (t->itemID);
        return buses;
    };

    const auto before = soloed();
    track.setSolo (on);
    if (soloed() != before)
        edit.restartPlayback();
}

} // namespace label::sends
