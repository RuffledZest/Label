#include "daw/Sidechain.h"

#include "daw/Sends.h"
#include "isolation/IsolatedPlugin.h"

namespace label::sidechain
{

namespace
{
    te::AudioTrack* ownerOf (te::Plugin& plugin) { return dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()); }

    /** The buses a track's sound reaches through its sends, and theirs, and so on. */
    juce::Array<te::AudioTrack*> busesFedBy (te::AudioTrack& track)
    {
        juce::Array<te::AudioTrack*> reached;
        juce::Array<te::AudioTrack*> toVisit { &track };

        while (! toVisit.isEmpty())
        {
            auto* from = toVisit.removeAndReturn (toVisit.size() - 1);

            for (auto* send : sends::sendsOf (*from))
                if (auto* bus = sends::findBus (track.edit, send->getBusNumber()); bus != nullptr && ! reached.contains (bus))
                {
                    reached.add (bus);
                    toVisit.add (bus);
                }
        }

        return reached;
    }
}

bool hasKey (te::Plugin& plugin)
{
    if (dynamic_cast<te::CompressorPlugin*> (&plugin) != nullptr)
        return true;

    // A third-party plugin with more inputs than its main ones, running inside Label.
    if (auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin))
        return dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()) == nullptr && plugin.canSidechain();

    return false;
}

juce::Array<te::AudioTrack*> keySources (te::Plugin& plugin)
{
    juce::Array<te::AudioTrack*> sources;
    auto* owner = ownerOf (plugin);

    if (owner == nullptr || ! hasKey (plugin))
        return sources;

    const auto fed = busesFedBy (*owner);

    for (auto* track : te::getAudioTracks (plugin.edit))
        if (track != owner && ! fed.contains (track))
            sources.add (track);

    return sources;
}

te::AudioTrack* keyOf (te::Plugin& plugin)
{
    const auto id = plugin.getSidechainSourceID();
    return id.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (plugin.edit, id)) : nullptr;
}

bool setKey (te::Plugin& plugin, te::AudioTrack* source)
{
    if (! hasKey (plugin) || (source != nullptr && ! keySources (plugin).contains (source)))
        return false;

    plugin.setSidechainSourceID (source != nullptr ? source->itemID : te::EditItemID());

    // The key's channels go to the effect's extra input (Tracktion's guess: the key's two
    // channels to the inputs after the main ones), once.
    if (source != nullptr && plugin.getNumWires() == 0)
        plugin.guessSidechainRouting();

    // The Compressor listens to its key input only when told to.
    if (auto* compressor = dynamic_cast<te::CompressorPlugin*> (&plugin))
        compressor->useSidechainTrigger = source != nullptr;

    return true;
}

} // namespace label::sidechain
