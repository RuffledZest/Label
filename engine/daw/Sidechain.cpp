#include "daw/Sidechain.h"

#include "daw/Folders.h"
#include "daw/Outputs.h"
#include "daw/Sends.h"
#include "dsp/Compressor.h"
#include "dsp/Dynamics.h"

namespace label::sidechain
{

namespace
{
    te::AudioTrack* ownerOf (te::Plugin& plugin) { return dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()); }

    /** Where a track's sound goes besides the master: the buses it sends to or plays into, and the tracks
        whose effects it keys. */
    juce::Array<te::AudioTrack*> next (te::AudioTrack& track, const te::Plugin* ignoring)
    {
        juce::Array<te::AudioTrack*> to;

        for (auto* send : sends::sendsOf (track))
            if (auto* bus = sends::findBus (track.edit, send->getBusNumber()))
                to.addIfNotAlreadyThere (bus);

        // The bus it is set to play into counts in a folder too, where it plays into the folder: a key
        // allowed there would make a loop once the track is taken out.
        if (auto* bus = sends::findBus (track.edit, outputs::savedBusOf (track)); bus != nullptr && bus != &track)
            to.addIfNotAlreadyThere (bus);
        if (auto* folder = folders::folderOf (track))
            if (auto* bus = sends::findBus (track.edit, outputs::savedBusOf (*folder)))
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
    return (dynamic_cast<CompressorEffect*> (&plugin) != nullptr || dynamic_cast<te::CompressorPlugin*> (&plugin) != nullptr
            || dynamic_cast<GateEffect*> (&plugin) != nullptr)
           && ownerOf (plugin) != nullptr;
}

namespace
{
/** Every track a's sound reaches (sends, keys), as far as they go; a itself only through a loop. */
juce::Array<te::AudioTrack*> reachedFrom (te::AudioTrack& a, const te::Plugin* ignoring)
{
    juce::Array<te::AudioTrack*> reached;
    juce::Array<te::AudioTrack*> toVisit { &a };

    while (! toVisit.isEmpty())
        for (auto* to : next (*toVisit.removeAndReturn (toVisit.size() - 1), ignoring))
            if (! reached.contains (to))
            {
                reached.add (to);
                toVisit.add (to);
            }

    return reached;
}
}

bool reaches (te::AudioTrack& a, te::AudioTrack& b, const te::Plugin* ignoring)
{
    return reachedFrom (a, ignoring).contains (&b);
}

juce::Array<te::AudioTrack*> keySources (te::Plugin& plugin)
{
    juce::Array<te::AudioTrack*> sources;
    auto* owner = ownerOf (plugin);

    if (owner == nullptr || ! hasKey (plugin))
        return sources;

    // A key S makes S's sound reach the owner: refused when the owner's already reaches S.
    // (The key this effect has now doesn't count against changing it.) One search from the owner
    // answers that for every track at once: asked per track, a 200-track song took seconds per
    // refresh (every Compressor lists its sources in every snapshot).
    const auto reached = reachedFrom (*owner, &plugin);

    for (auto* track : te::getAudioTracks (plugin.edit))
        if (track != owner && ! reached.contains (track))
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
