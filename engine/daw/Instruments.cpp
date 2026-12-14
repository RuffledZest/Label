#include "daw/Instruments.h"
#include "vocal/core/VocalPlugin.h"
#include "dsp/ChannelInput.h"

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
    static const std::vector<Preset> list { { "keys", "Keys" }, { "bass", "Bass" }, { "lead", "Lead" }, { "pad", "Pad" } };
    return list;
}

te::Plugin::Ptr create (te::Edit& edit, const juce::String& presetId)
{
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

void appendUserPlugin (te::AudioTrack& track, const te::Plugin::Ptr& plugin)
{
    // Track plugins run top to bottom; user plugins go before the track's own volume/pan, and
    // before any pre-fader send (which taps the chain's end, after the inserts).
    int index = 0;

    for (auto* existing : track.pluginList)
    {
        if (dynamic_cast<te::VolumeAndPanPlugin*> (existing) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (existing) != nullptr
            || dynamic_cast<te::AuxSendPlugin*> (existing) != nullptr)
            break;

        ++index;
    }

    track.pluginList.insertPlugin (plugin, index, nullptr);
}

} // namespace label::instruments
