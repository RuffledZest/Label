#include "daw/Instruments.h"
#include "daw/Effects.h"
#include "daw/Automation.h"
#include "daw/Sidechain.h"
#include "vocal/core/VocalPlugin.h"
#include "dsp/Arpeggiator.h"
#include "dsp/ChannelInput.h"
#include "dsp/Chords.h"
#include "dsp/DrumSampler.h"
#include "dsp/JapaneseInstruments.h"
#include "dsp/Sampler.h"

namespace label::instruments
{

namespace
{
    const juce::Identifier kindProperty ("labelKind");

    // A real container: an initializer_list returned from a function would dangle.
    using Settings = std::vector<std::pair<const char*, juce::var>>;

    // 4OSC wave shapes, by Tracktion's own numbers. (They were written as numbers here, in another
    // order: until December 2026 the bass and the lead had noise where they should have a square.)
    constexpr int sine = te::Oscillator::sine, square = te::Oscillator::square, saw = te::Oscillator::saw,
                  triangle = te::Oscillator::triangle, noise = te::Oscillator::noise;

    // filterType: 1 low-pass. filterFreq is a MIDI note number (69 = 440 Hz).
    // voiceMode: 0 mono, 1 legato, 2 poly.
    Settings settingsFor (const juce::String& id)
    {
        if (id == "bass")
            return { { "voiceMode", 1 }, { "waveShape1", saw }, { "waveShape2", square }, { "tune2", -12.0 }, { "level2", -8.0 },
                     { "filterType", 1 }, { "filterFreq", 72.0 }, { "filterResonance", 20.0 },
                     { "filterAmount", 0.3 }, { "filterDecay", 0.25 }, { "filterSustain", 20.0 },
                     { "ampAttack", 0.003 }, { "ampDecay", 0.4 }, { "ampSustain", 75.0 }, { "ampRelease", 0.08 },
                     { "masterLevel", -10.0 } };

        if (id == "lead")
            return { { "waveShape1", saw }, { "voices1", 3 }, { "detune1", 0.15 }, { "spread1", 40.0 },
                     { "waveShape2", square }, { "tune2", 12.0 }, { "level2", -14.0 },
                     { "filterType", 1 }, { "filterFreq", 100.0 }, { "filterResonance", 25.0 },
                     { "ampAttack", 0.01 }, { "ampDecay", 0.3 }, { "ampSustain", 80.0 }, { "ampRelease", 0.25 },
                     { "delayOn", true }, { "delayMix", 0.18 }, { "masterLevel", -8.0 } };

        if (id == "pad")
            return { { "waveShape1", saw }, { "voices1", 4 }, { "detune1", 0.25 }, { "spread1", 80.0 },
                     { "waveShape2", square }, { "tune2", 12.0 }, { "level2", -10.0 },
                     { "filterType", 1 }, { "filterFreq", 88.0 }, { "filterResonance", 10.0 },
                     { "ampAttack", 0.6 }, { "ampDecay", 1.0 }, { "ampSustain", 85.0 }, { "ampRelease", 1.4 },
                     { "chorusOn", true }, { "chorusMix", 0.4 }, { "reverbOn", true }, { "reverbSize", 0.7 }, { "reverbMix", 0.3 },
                     { "masterLevel", -15.0 } };

        // ---- The library's (Browser, Instruments) ----------------------------------------------
        if (id == "electric-piano")
            return { { "waveShape1", sine }, { "waveShape2", sine }, { "tune2", 12.0 }, { "level2", -16.0 },
                     { "waveShape3", sine }, { "tune3", 36.0 }, { "level3", -30.0 },
                     { "filterType", 1 }, { "filterFreq", 92.0 }, { "filterVelocity", 40.0 }, { "filterResonance", 5.0 },
                     { "ampAttack", 0.002 }, { "ampDecay", 2.2 }, { "ampSustain", 12.0 }, { "ampRelease", 0.3 },
                     { "chorusOn", true }, { "chorusMix", 0.3 }, { "chorusSpeed", 0.8 }, { "masterLevel", -8.0 } };

        if (id == "organ")
            return { { "waveShape1", sine }, { "waveShape2", sine }, { "tune2", 12.0 }, { "level2", -3.0 },
                     { "waveShape3", sine }, { "tune3", 19.0 }, { "level3", -8.0 }, { "waveShape4", sine }, { "tune4", -12.0 }, { "level4", -5.0 },
                     { "ampAttack", 0.004 }, { "ampDecay", 0.1 }, { "ampSustain", 100.0 }, { "ampRelease", 0.04 }, { "ampVelocity", 20.0 },
                     { "chorusOn", true }, { "chorusMix", 0.35 }, { "chorusSpeed", 5.5 }, { "chorusDepth", 1.0 }, { "masterLevel", -24.0 } };

        if (id == "clav")
            return { { "waveShape1", square }, { "pulseWidth1", 0.18 }, { "waveShape2", saw }, { "level2", -12.0 },
                     { "filterType", 1 }, { "filterFreq", 84.0 }, { "filterResonance", 30.0 }, { "filterAmount", 0.25 }, { "filterAttack", 0.0 },
                     { "filterDecay", 0.15 }, { "filterSustain", 10.0 }, { "filterVelocity", 30.0 },
                     { "ampAttack", 0.001 }, { "ampDecay", 0.7 }, { "ampSustain", 10.0 }, { "ampRelease", 0.06 }, { "masterLevel", -12.0 } };

        if (id == "sub-bass")
            return { { "voiceMode", 1 }, { "waveShape1", sine }, { "waveShape2", triangle }, { "level2", -14.0 }, { "legato", 40.0 },
                     { "ampAttack", 0.006 }, { "ampDecay", 0.4 }, { "ampSustain", 90.0 }, { "ampRelease", 0.08 }, { "masterLevel", -8.0 } };

        if (id == "acid-bass")
            return { { "voiceMode", 1 }, { "waveShape1", saw }, { "legato", 50.0 },
                     { "filterType", 1 }, { "filterSlope", 24 }, { "filterFreq", 52.0 }, { "filterResonance", 65.0 }, { "filterAmount", 0.4 },
                     { "filterAttack", 0.0 }, { "filterDecay", 0.28 }, { "filterSustain", 5.0 }, { "filterVelocity", 40.0 },
                     { "ampAttack", 0.002 }, { "ampDecay", 0.5 }, { "ampSustain", 60.0 }, { "ampRelease", 0.05 },
                     { "distortionOn", true }, { "distortion", 0.15 }, { "masterLevel", -10.0 } };

        if (id == "wide-bass")
            return { { "voiceMode", 1 }, { "waveShape1", saw }, { "voices1", 3 }, { "detune1", 0.22 }, { "spread1", 60.0 },
                     { "waveShape2", sine }, { "tune2", -12.0 }, { "level2", -4.0 },
                     { "filterType", 1 }, { "filterSlope", 24 }, { "filterFreq", 68.0 }, { "filterResonance", 12.0 },
                     { "ampAttack", 0.006 }, { "ampDecay", 0.5 }, { "ampSustain", 90.0 }, { "ampRelease", 0.12 }, { "masterLevel", -8.0 } };

        if (id == "square-lead")
            return { { "voiceMode", 1 }, { "waveShape1", square }, { "legato", 45.0 }, { "waveShape2", square }, { "fineTune2", 8.0 }, { "level2", -6.0 },
                     { "filterType", 1 }, { "filterFreq", 96.0 }, { "filterResonance", 10.0 },
                     { "ampAttack", 0.005 }, { "ampDecay", 0.2 }, { "ampSustain", 85.0 }, { "ampRelease", 0.12 },
                     { "delayOn", true }, { "delay", 0.75 }, { "delayMix", 0.15 }, { "masterLevel", -14.0 } };

        if (id == "soft-lead")
            return { { "voiceMode", 1 }, { "waveShape1", triangle }, { "legato", 70.0 }, { "waveShape2", sine }, { "tune2", 12.0 }, { "level2", -16.0 },
                     { "ampAttack", 0.03 }, { "ampDecay", 0.4 }, { "ampSustain", 85.0 }, { "ampRelease", 0.2 },
                     { "reverbOn", true }, { "reverbSize", 0.5 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.2 }, { "masterLevel", -14.0 } };

        if (id == "supersaw")
            return { { "waveShape1", saw }, { "voices1", 7 }, { "detune1", 0.28 }, { "spread1", 90.0 },
                     { "waveShape2", saw }, { "tune2", 12.0 }, { "voices2", 5 }, { "detune2", 0.2 }, { "spread2", -80.0 }, { "level2", -9.0 },
                     { "filterType", 1 }, { "filterFreq", 116.0 }, { "filterResonance", 5.0 },
                     { "ampAttack", 0.008 }, { "ampDecay", 0.6 }, { "ampSustain", 80.0 }, { "ampRelease", 0.3 },
                     { "reverbOn", true }, { "reverbSize", 0.6 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.18 }, { "masterLevel", -14.0 } };

        if (id == "warm-pad")
            return { { "waveShape1", saw }, { "voices1", 3 }, { "detune1", 0.14 }, { "spread1", 70.0 }, { "waveShape2", sine }, { "tune2", -12.0 }, { "level2", -8.0 },
                     { "filterType", 1 }, { "filterSlope", 24 }, { "filterFreq", 76.0 }, { "filterResonance", 6.0 }, { "filterAmount", 0.1 }, { "filterAttack", 1.6 },
                     { "ampAttack", 0.5 }, { "ampDecay", 1.0 }, { "ampSustain", 90.0 }, { "ampRelease", 1.6 },
                     { "chorusOn", true }, { "chorusMix", 0.35 }, { "chorusSpeed", 0.4 },
                     { "reverbOn", true }, { "reverbSize", 0.8 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.25 }, { "masterLevel", -15.0 } };

        if (id == "glass-pad")
            return { { "waveShape1", sine }, { "waveShape2", sine }, { "tune2", 19.0 }, { "level2", -10.0 }, { "pan2", -0.5 },
                     { "waveShape3", sine }, { "tune3", 24.0 }, { "fineTune3", 6.0 }, { "level3", -12.0 }, { "pan3", 0.5 },
                     { "ampAttack", 0.35 }, { "ampDecay", 2.0 }, { "ampSustain", 70.0 }, { "ampRelease", 2.2 },
                     { "chorusOn", true }, { "chorusMix", 0.4 }, { "chorusSpeed", 0.6 },
                     { "reverbOn", true }, { "reverbSize", 0.9 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.4 }, { "masterLevel", -20.0 } };

        if (id == "air-pad")
            return { { "waveShape1", triangle }, { "voices1", 3 }, { "detune1", 0.12 }, { "spread1", 80.0 }, { "waveShape2", noise }, { "level2", -26.0 },
                     { "filterType", 1 }, { "filterFreq", 100.0 }, { "filterResonance", 15.0 },
                     { "ampAttack", 0.8 }, { "ampDecay", 1.0 }, { "ampSustain", 90.0 }, { "ampRelease", 1.8 },
                     { "reverbOn", true }, { "reverbSize", 0.85 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.4 }, { "masterLevel", -15.0 } };

        if (id == "pluck")
            return { { "waveShape1", saw }, { "voices1", 2 }, { "detune1", 0.1 }, { "spread1", 50.0 }, { "waveShape2", square }, { "tune2", 12.0 }, { "level2", -14.0 },
                     { "filterType", 1 }, { "filterFreq", 64.0 }, { "filterResonance", 15.0 }, { "filterAmount", 0.4 },
                     { "filterAttack", 0.0 }, { "filterDecay", 0.22 }, { "filterSustain", 0.0 },
                     { "ampAttack", 0.001 }, { "ampDecay", 0.45 }, { "ampSustain", 0.0 }, { "ampRelease", 0.3 },
                     { "delayOn", true }, { "delay", 0.75 }, { "delayMix", 0.2 }, { "masterLevel", -6.0 } };

        if (id == "harp")
            return { { "waveShape1", triangle }, { "waveShape2", sine }, { "tune2", 12.0 }, { "level2", -10.0 }, { "waveShape3", saw }, { "level3", -24.0 },
                     { "filterType", 1 }, { "filterFreq", 90.0 }, { "filterAmount", 0.15 }, { "filterAttack", 0.0 }, { "filterDecay", 0.3 }, { "filterSustain", 0.0 },
                     { "ampAttack", 0.001 }, { "ampDecay", 1.6 }, { "ampSustain", 0.0 }, { "ampRelease", 0.9 },
                     { "reverbOn", true }, { "reverbSize", 0.6 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.2 }, { "masterLevel", -13.0 } };

        if (id == "marimba")
            return { { "waveShape1", sine }, { "waveShape2", sine }, { "tune2", 24.0 }, { "level2", -14.0 }, { "waveShape3", sine }, { "tune3", 36.0 }, { "fineTune3", -40.0 }, { "level3", -24.0 },
                     { "ampAttack", 0.001 }, { "ampDecay", 0.55 }, { "ampSustain", 0.0 }, { "ampRelease", 0.35 },
                     { "reverbOn", true }, { "reverbSize", 0.35 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.12 }, { "masterLevel", -14.0 } };

        if (id == "strings")
            return { { "waveShape1", saw }, { "voices1", 4 }, { "detune1", 0.16 }, { "spread1", 70.0 }, { "waveShape2", saw }, { "tune2", 12.0 }, { "level2", -13.0 },
                     { "filterType", 1 }, { "filterFreq", 95.0 }, { "filterResonance", 4.0 },
                     { "ampAttack", 0.18 }, { "ampDecay", 0.6 }, { "ampSustain", 85.0 }, { "ampRelease", 0.45 },
                     { "chorusOn", true }, { "chorusMix", 0.35 }, { "chorusSpeed", 0.9 },
                     { "reverbOn", true }, { "reverbSize", 0.65 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.22 }, { "masterLevel", -13.0 } };

        if (id == "brass")
            return { { "waveShape1", saw }, { "waveShape2", saw }, { "fineTune2", 9.0 }, { "level2", -3.0 },
                     { "filterType", 1 }, { "filterFreq", 66.0 }, { "filterResonance", 8.0 }, { "filterAmount", 0.28 },
                     { "filterAttack", 0.07 }, { "filterDecay", 0.5 }, { "filterSustain", 55.0 }, { "filterVelocity", 30.0 },
                     { "ampAttack", 0.03 }, { "ampDecay", 0.4 }, { "ampSustain", 85.0 }, { "ampRelease", 0.14 },
                     { "reverbOn", true }, { "reverbSize", 0.45 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.14 }, { "masterLevel", -18.0 } };

        if (id == "flute")
            return { { "waveShape1", sine }, { "waveShape2", triangle }, { "level2", -9.0 }, { "waveShape3", noise }, { "level3", -34.0 },
                     { "filterType", 1 }, { "filterFreq", 102.0 },
                     { "ampAttack", 0.06 }, { "ampDecay", 0.3 }, { "ampSustain", 85.0 }, { "ampRelease", 0.14 },
                     { "reverbOn", true }, { "reverbSize", 0.6 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.22 }, { "masterLevel", -19.0 } };

        // Partials at a struck bar's or bell's pitches, not a string's.
        if (id == "bell")
            return { { "waveShape1", sine }, { "waveShape2", sine }, { "tune2", 17.0 }, { "fineTune2", 30.0 }, { "level2", -8.0 },
                     { "waveShape3", sine }, { "tune3", 29.0 }, { "fineTune3", -20.0 }, { "level3", -14.0 }, { "waveShape4", sine }, { "tune4", -12.0 }, { "level4", -14.0 },
                     { "ampAttack", 0.001 }, { "ampDecay", 3.2 }, { "ampSustain", 0.0 }, { "ampRelease", 2.0 },
                     { "reverbOn", true }, { "reverbSize", 0.75 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.28 }, { "masterLevel", -16.0 } };

        if (id == "music-box")
            return { { "waveShape1", sine }, { "tune1", 12.0 }, { "waveShape2", sine }, { "tune2", 36.0 }, { "fineTune2", 15.0 }, { "level2", -15.0 },
                     { "ampAttack", 0.001 }, { "ampDecay", 1.3 }, { "ampSustain", 0.0 }, { "ampRelease", 1.0 },
                     { "reverbOn", true }, { "reverbSize", 0.5 }, { "reverbWidth", 1.0 }, { "reverbMix", 0.22 }, { "masterLevel", -13.0 } };

        // keys (default): soft electric-piano-like tone
        return { { "waveShape1", sine }, { "waveShape2", square }, { "tune2", 12.0 }, { "level2", -12.0 },
                 { "filterType", 1 }, { "filterFreq", 104.0 }, { "filterResonance", 5.0 },
                 { "ampAttack", 0.004 }, { "ampDecay", 1.2 }, { "ampSustain", 35.0 }, { "ampRelease", 0.35 },
                 { "masterLevel", -12.5 } };
    }
}

const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list {
        { "keys", "Keys", "" }, { "bass", "Bass", "" }, { "lead", "Lead", "" }, { "pad", "Pad", "" }, { "drums", "Drums", "" }, { "sampler", "Sampler", "" },
        { "electric-piano", "Electric Piano", "Keys" }, { "organ", "Organ", "Keys" }, { "clav", "Clav", "Keys" },
        { "sub-bass", "Sub Bass", "Basses" }, { "acid-bass", "Acid Bass", "Basses" }, { "wide-bass", "Wide Bass", "Basses" },
        { "square-lead", "Square Lead", "Leads" }, { "soft-lead", "Soft Lead", "Leads" }, { "supersaw", "Supersaw", "Leads" },
        { "warm-pad", "Warm Pad", "Pads" }, { "glass-pad", "Glass Pad", "Pads" }, { "air-pad", "Air Pad", "Pads" },
        { "pluck", "Pluck", "Plucks and mallets" }, { "harp", "Harp", "Plucks and mallets" }, { "marimba", "Marimba", "Plucks and mallets" },
        { "strings", "Strings", "Strings and winds" }, { "brass", "Synth Brass", "Strings and winds" }, { "flute", "Flute", "Strings and winds" },
        { "bell", "Bell", "Bells" }, { "music-box", "Music Box", "Bells" },
        { "kit-boom", "Boom Kit", "Drum kits" }, { "kit-dance", "Dance Kit", "Drum kits" }, { "kit-lofi", "Lo-Fi Kit", "Drum kits" },
        { "koto", "Koto", "Japanese instruments" }, { "shamisen", "Shamisen", "Japanese instruments" }, { "biwa", "Biwa", "Japanese instruments" },
        { "shakuhachi", "Shakuhachi", "Japanese instruments" }, { "shinobue", "Shinobue", "Japanese instruments" }, { "kit-taiko", "Taiko", "Japanese instruments" },
    };
    return list;
}

te::Plugin::Ptr create (te::Edit& edit, const juce::String& presetId)
{
    if (presetId == "drums")
        return edit.getPluginCache().createNewPlugin (DrumSampler::xmlTypeName, {});
    if (presetId.startsWith ("kit-"))
    {
        auto drums = edit.getPluginCache().createNewPlugin (DrumSampler::xmlTypeName, {});
        if (auto* sampler = dynamic_cast<DrumSampler*> (drums.get()))
            sampler->setKit (presetId.substring (4), nullptr);
        return drums;
    }
    if (presetId == "sampler")
        return edit.getPluginCache().createNewPlugin (Sampler::xmlTypeName, {}); // silent until it has a file

    // Modelled ones (dsp/JapaneseInstruments).
    const auto plucked = presetId == "koto" || presetId == "shamisen" || presetId == "biwa";
    if (plucked || presetId == "shakuhachi" || presetId == "shinobue")
    {
        auto made = edit.getPluginCache().createNewPlugin (plucked ? PluckedInstrument::xmlTypeName : FluteInstrument::xmlTypeName, {});
        if (auto* instrument = dynamic_cast<ModelledInstrument*> (made.get()))
            instrument->setInstrument (presetId, nullptr);
        if (auto* strings = dynamic_cast<PluckedInstrument*> (made.get()); strings != nullptr && presetId == "koto")
            strings->buzz->setParameter (0.0f, juce::sendNotificationSync); // a koto's bridges let the string ring clean
        return made;
    }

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
    auto place = endOfInserts (track);

    // One that works on notes goes right before the instrument (after others like it, but chords go
    // before an arpeggiator, which plays their notes in turn).
    const auto makesChords = dynamic_cast<ChordsPlugin*> (plugin.get()) != nullptr;
    if (effects::isMidi (*plugin))
        for (auto* p : userPlugins (track))
            if (p->isSynth() || (makesChords && dynamic_cast<ArpeggiatorPlugin*> (p) != nullptr))
            {
                place = track.pluginList.indexOf (p);
                break;
            }

    track.pluginList.insertPlugin (plugin, place, nullptr);
}

void replace (te::AudioTrack& track, const te::Plugin::Ptr& plugin, const juce::String& name)
{
    int place = -1; // no instrument (removed): first, as an instrument is, but for MIDI effects
    juce::StringArray oldNames;

    for (auto* old : userPlugins (track))
    {
        if (! old->isSynth())
            continue;

        if (place < 0)
            place = track.pluginList.indexOf (old);
        oldNames.add (old->getName());
        old->deleteFromParent();
    }

    if (place < 0)
    {
        place = endOfInserts (track);
        for (auto* other : userPlugins (track))
            if (! effects::isMidi (*other))
            {
                place = track.pluginList.indexOf (other);
                break;
            }
    }

    track.pluginList.insertPlugin (plugin, place, nullptr);

    for (const auto& p : presets())
        oldNames.add (p.name);
    if (oldNames.contains (track.getName()))
        track.setName (name);
}

/** The instrument and the MIDI effects before it: they keep their places. */
static bool isPinned (te::Plugin& plugin)
{
    return plugin.isSynth() || effects::isMidi (plugin);
}

bool isMovableEffect (te::Plugin& plugin)
{
    auto* owner = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()); // null on the master
    return owner != nullptr && ! isPinned (plugin) && userPlugins (*owner).contains (&plugin);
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
    int first = 0;
    while (first < others.size() && isPinned (*others[first]))
        ++first;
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
