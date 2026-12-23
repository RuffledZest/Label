#include "daw/Instruments.h"
#include "daw/Automation.h"
#include "daw/Sidechain.h"
#include "vocal/core/VocalPlugin.h"
#include "dsp/ChannelInput.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"

namespace label::instruments
{

namespace
{
    const juce::Identifier kindProperty ("labelKind");

    // A real container: an initializer_list returned from a function would dangle.
    using Settings = std::vector<std::pair<const char*, juce::var>>;

    // 4OSC wave shapes: 1 sine, 2 triangle, 3 saw up, 4 saw down, 5 square.
    // filterType: 1 low-pass. filterFreq is a MIDI note number (69 = 440 Hz).
    // voiceMode: 0 mono, 1 legato, 2 poly.
    Settings settingsFor (const juce::String& id)
    {
        if (id == "bass")
            return { { "voiceMode", 1 }, { "waveShape1", 4 }, { "waveShape2", 5 }, { "tune2", -12.0 }, { "level2", -8.0 },
                     { "filterType", 1 }, { "filterFreq", 72.0 }, { "filterResonance", 20.0 },
                     { "filterAmount", 0.3 }, { "filterDecay", 0.25 }, { "filterSustain", 20.0 },
                     { "ampAttack", 0.003 }, { "ampDecay", 0.4 }, { "ampSustain", 75.0 }, { "ampRelease", 0.08 },
                     { "masterLevel", -10.0 } };

        if (id == "lead")
            return { { "waveShape1", 3 }, { "voices1", 3 }, { "detune1", 0.15 }, { "spread1", 40.0 },
                     { "waveShape2", 5 }, { "tune2", 12.0 }, { "level2", -14.0 },
                     { "filterType", 1 }, { "filterFreq", 100.0 }, { "filterResonance", 25.0 },
                     { "ampAttack", 0.01 }, { "ampDecay", 0.3 }, { "ampSustain", 80.0 }, { "ampRelease", 0.25 },
                     { "delayOn", true }, { "delayMix", 0.18 }, { "masterLevel", -8.0 } };

        if (id == "pad")
            return { { "waveShape1", 3 }, { "voices1", 4 }, { "detune1", 0.25 }, { "spread1", 80.0 },
                     { "waveShape2", 2 }, { "tune2", 12.0 }, { "level2", -10.0 },
                     { "filterType", 1 }, { "filterFreq", 88.0 }, { "filterResonance", 10.0 },
                     { "ampAttack", 0.6 }, { "ampDecay", 1.0 }, { "ampSustain", 85.0 }, { "ampRelease", 1.4 },
                     { "chorusOn", true }, { "chorusMix", 0.4 }, { "reverbOn", true }, { "reverbSize", 0.7 }, { "reverbMix", 0.3 },
                     { "masterLevel", -15.0 } };

        // keys (default): soft electric-piano-like tone
        return { { "waveShape1", 1 }, { "waveShape2", 2 }, { "tune2", 12.0 }, { "level2", -12.0 },
                 { "filterType", 1 }, { "filterFreq", 104.0 }, { "filterResonance", 5.0 },
                 { "ampAttack", 0.004 }, { "ampDecay", 1.2 }, { "ampSustain", 35.0 }, { "ampRelease", 0.35 },
                 { "masterLevel", -12.5 } };
    }
}

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list { { "keys", "Keys" }, { "bass", "Bass" }, { "lead", "Lead" }, { "pad", "Pad" }, { "drums", "Drums" }, { "sampler", "Sampler" } };
    return list;
}

te::Plugin::Ptr create (te::Edit& edit, const juce::String& presetId)
{
    if (presetId == "drums")
        return edit.getPluginCache().createNewPlugin (DrumSampler::xmlTypeName, {});
    if (presetId == "sampler")
        return edit.getPluginCache().createNewPlugin (Sampler::xmlTypeName, {}); // silent until it has a file

    auto plugin = edit.getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {});

    if (plugin == nullptr)
        return {};

    // Automatable parameters keep their own current value, so set those through the
    // parameter (it writes the state too); everything else lives only in the state.
    for (const auto& [key, value] : settingsFor (presetId))
    {
        if (auto param = plugin->getAutomatableParameterByID (key))
            param->setParameter ((float) value, juce::sendNotificationSync);
        else
            plugin->state.setProperty (key, value, nullptr);
    }

    return plugin;
}

juce::String kindOf (const te::Track& track)
{
    return track.state.getProperty (kindProperty, "audio").toString();
}

void setKind (te::Track& track, const juce::String& kind)
{
    track.state.setProperty (kindProperty, kind, nullptr);
}

void newClipCreated (te::Clip& clip)
{
    if (auto* midi = dynamic_cast<te::MidiClip*> (&clip))
        midi->setUsesProxy (false);
}

juce::Array<te::Plugin*> userPlugins (te::AudioTrack& track)
{
    juce::Array<te::Plugin*> result;

    for (auto* plugin : track.pluginList)
        if (dynamic_cast<te::VolumeAndPanPlugin*> (plugin) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (plugin) == nullptr
            && dynamic_cast<te::AuxSendPlugin*> (plugin) == nullptr && dynamic_cast<te::AuxReturnPlugin*> (plugin) == nullptr
            && dynamic_cast<VocalPlugin*> (plugin) == nullptr && dynamic_cast<ChannelInputPlugin*> (plugin) == nullptr)
            result.add (plugin);

    return result;
}

namespace
{
    /** Where the inserts end in the track's plugin list: track plugins run top to bottom, and
        user plugins go before the track's own volume/pan and before any pre-fader send (which
        taps the chain's end, after the inserts). */
    int endOfInserts (te::AudioTrack& track)
    {
        int index = 0;

        for (auto* existing : track.pluginList)
        {
            if (dynamic_cast<te::VolumeAndPanPlugin*> (existing) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (existing) != nullptr
                || dynamic_cast<te::AuxSendPlugin*> (existing) != nullptr)
                break;

            ++index;
        }

        return index;
    }
}

void appendUserPlugin (te::AudioTrack& track, const te::Plugin::Ptr& plugin)
{
    track.pluginList.insertPlugin (plugin, endOfInserts (track), nullptr);
}

bool isMovableEffect (te::Plugin& plugin)
{
    auto* owner = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()); // null on the master
    return owner != nullptr && ! plugin.isSynth() && userPlugins (*owner).contains (&plugin);
}

te::Plugin* placeUserPlugin (te::Plugin& plugin, te::AudioTrack& dest, int index, bool copy)
{
    if (! isMovableEffect (plugin))
        return nullptr;

    auto& source = *dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack());
    auto& edit = dest.edit;
    auto* um = &edit.getUndoManager();
    const auto moving = ! copy;
    const auto sameTrack = moving && plugin.getOwnerTrack() == &dest;

    // The places it can go: between the other user plugins, after the instrument.
    auto others = userPlugins (dest);
    others.removeFirstMatchingValue (&plugin);
    const auto first = ! others.isEmpty() && others.getFirst()->isSynth() ? 1 : 0;
    index = juce::jlimit (first, others.size(), index);

    // The plugin it goes before (nullptr: at the end of the inserts).
    auto* before = index < others.size() ? others[index] : nullptr;

    if (sameTrack)
    {
        // Within the track its state moves among the track's children (clips and other things
        // sit there too): the plugin object stays, so nothing is reloaded.
        auto parent = plugin.state.getParent();
        const auto from = parent.indexOf (plugin.state);
        int to;

        if (before != nullptr)
        {
            to = parent.indexOf (before->state);
        }
        else
        {
            const auto end = endOfInserts (dest); // the list index of the fader section
            to = end < dest.pluginList.size() ? parent.indexOf (dest.pluginList[end]->state) : parent.getNumChildren();
        }

        if (from < to)
            --to; // moveChild's index is where it ends up, counted without it

        if (from != to)
            parent.moveChild (from, juce::jlimit (0, parent.getNumChildren() - 1, to), um);

        return &plugin;
    }

    te::Plugin::Ptr placed;

    if (copy)
    {
        // Its settings as they are now (a third-party plugin writes them into its state first),
        // without its automation: that stays with the original. Fresh ids for the copy.
        if (dynamic_cast<te::FourOscPlugin*> (&plugin) != nullptr)
            plugin.te::Plugin::flushPluginStateToValueTree();
        else
            plugin.flushPluginStateToValueTree();

        auto state = automation::stableStateOf (plugin);
        te::EditItemID::remapIDs (state, nullptr, edit);
        placed = edit.getPluginCache().createNewPlugin (state);

        if (placed == nullptr)
            return nullptr;
    }
    else
    {
        placed = &plugin;
        plugin.removeFromParent(); // in the open undo step, like the insert below

        // Lanes the user opened for its parameters show on the track it goes to. (Which lanes
        // are open is view state, outside undo: the source keeps its entries, so they show
        // again if the move is undone or the effect comes back.)
        const auto prefix = plugin.itemID.toString() + "/";

        for (const auto& key : automation::shownLanes (source))
            if (key.startsWith (prefix))
                automation::setShown (dest, key, true);
    }

    const auto listIndex = before != nullptr ? dest.pluginList.indexOf (before) : endOfInserts (dest);
    dest.pluginList.insertPlugin (placed, listIndex, nullptr);

    // On the track that keys it, a sidechain key would be its own sound (Tracktion drops that
    // route and the effect hears silence), and a key that now loops goes too: no key.
    if (auto* key = sidechain::keyOf (*placed); key != nullptr && ! sidechain::keySources (*placed).contains (key))
        sidechain::setKey (*placed, nullptr);

    return placed.get();
}

} // namespace label::instruments
