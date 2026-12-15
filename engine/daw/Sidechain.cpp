#include "daw/Sidechain.h"

#include "daw/Sends.h"
#include "dsp/Dynamics.h"

namespace label::sidechain
{

namespace
{
    te::AudioTrack* ownerOf (te::Plugin& plugin) { return dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()); }

    /** Where a track's sound goes besides the master: the buses it sends to, and the tracks
        whose effects it keys. */
    juce::Array<te::AudioTrack*> next (te::AudioTrack& track, const te::Plugin* ignoring)
    {
        juce::Array<te::AudioTrack*> to;

        for (auto* send : sends::sendsOf (track))
            if (auto* bus = sends::findBus (track.edit, send->getBusNumber()))
                to.addIfNotAlreadyThere (bus);

        for (auto* other : te::getAudioTracks (track.edit))
            for (auto* p : other->pluginList)
                if (p != ignoring && p->getSidechainSourceID() == track.itemID)
                    to.addIfNotAlreadyThere (other);

        return to;
    }

    /** The Compressor and the Gate listen to their key input only when told to: one saved
        property for both (the Compressor's "sidechain trigger"). */
    void listenToKey (te::Plugin& plugin, bool listen)
    {
        plugin.state.setProperty (te::IDs::sidechainTrigger, listen, plugin.getUndoManager());
    }

    void clearKey (te::Plugin& plugin)
    {
        plugin.setSidechainSourceID ({});
        listenToKey (plugin, false);
    }
}

bool hasKey (te::Plugin& plugin)
{
    return (dynamic_cast<te::CompressorPlugin*> (&plugin) != nullptr || dynamic_cast<GateEffect*> (&plugin) != nullptr)
           && ownerOf (plugin) != nullptr;
}

bool reaches (te::AudioTrack& a, te::AudioTrack& b, const te::Plugin* ignoring)
{
    juce::Array<te::AudioTrack*> seen { &a };
    juce::Array<te::AudioTrack*> toVisit { &a };

    while (! toVisit.isEmpty())
        for (auto* to : next (*toVisit.removeAndReturn (toVisit.size() - 1), ignoring))
        {
            if (to == &b)
                return true;

            if (! seen.contains (to))
            {
                seen.add (to);
                toVisit.add (to);
            }
        }

    return false;
}

juce::Array<te::AudioTrack*> keySources (te::Plugin& plugin)
{
    juce::Array<te::AudioTrack*> sources;
    auto* owner = ownerOf (plugin);

    if (owner == nullptr || ! hasKey (plugin))
        return sources;

    // A key S makes S's sound reach the owner: refused when the owner's already reaches S.
    // (The key this effect has now doesn't count against changing it.)
    for (auto* track : te::getAudioTracks (plugin.edit))
        if (track != owner && ! reaches (*owner, *track, &plugin))
            sources.add (track);

    return sources;
}

te::AudioTrack* keyOf (te::Plugin& plugin)
{
    const auto id = plugin.getSidechainSourceID();
    return id.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (plugin.edit, id)) : nullptr;
}

void forgetSource (te::AudioTrack& source)
{
    for (auto* track : te::getAudioTracks (source.edit))
        for (auto* p : track->pluginList)
            if (p->getSidechainSourceID() == source.itemID)
                clearKey (*p);
}

void stripKeys (juce::ValueTree trackState)
{
    for (auto child : trackState)
    {
        if (child.hasType (te::IDs::PLUGIN))
        {
            child.removeProperty (te::IDs::sidechainSourceID, nullptr);
            child.removeProperty (te::IDs::sidechainTrigger, nullptr);
        }

        stripKeys (child);
    }
}

bool setKey (te::Plugin& plugin, te::AudioTrack* source)
{
    if (! hasKey (plugin) || (source != nullptr && ! keySources (plugin).contains (source)))
        return false;

    if (source == nullptr)
    {
        clearKey (plugin);
        return true;
    }

    plugin.setSidechainSourceID (source->itemID);

    // The key's channels go to the effect's extra input (Tracktion's guess: the key's two
    // channels to the inputs after the main ones), once.
    if (plugin.getNumWires() == 0)
        plugin.guessSidechainRouting();

    listenToKey (plugin, true);

    return true;
}

} // namespace label::sidechain
