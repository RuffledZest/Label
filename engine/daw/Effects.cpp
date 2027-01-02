#include "daw/Effects.h"
#include "daw/Sidechain.h"
#include "daw/SynthSound.h"
#include "dsp/Arpeggiator.h"
#include "dsp/Chords.h"
#include "dsp/ChannelInput.h"
#include "dsp/Compressor.h"
#include "dsp/Delay.h"
#include "dsp/Filter.h"
#include "dsp/Limiter.h"
#include "dsp/DrumSampler.h"
#include "dsp/JapaneseInstruments.h"
#include "dsp/DrumSounds.h"
#include "dsp/PlayedLevel.h"
#include "dsp/Sampler.h"
#include "dsp/Spectrum.h"
#include "dsp/Dynamics.h"
#include "dsp/Modulation.h"
#include "isolation/IsolatedPlugin.h"
#include "vocal/core/VocalPlugin.h"

namespace label::effects
{

namespace
{
    struct Definition
    {
        EffectType type;
        const char* tracktionType;
        std::vector<std::pair<const char*, float>> settings; // parameter id -> value
    };

    const std::vector<Definition>& definitions()
    {
        static const std::vector<Definition> list {
            { { "eq", "EQ" }, te::EqualiserPlugin::xmlTypeName, {} },
            // Label's own (dsp/Compressor): a ratio in decibels, a knee, and its reduction shown.
            { { "compressor", "Compressor" }, CompressorEffect::xmlTypeName, {} },
            // Label's own look-ahead peak limiter (Tracktion's compressor reacts to average level, so peaks pass).
            { { "limiter", "Limiter" }, LimiterPlugin::xmlTypeName, {} },
            { { "reverb", "Reverb" }, te::ReverbPlugin::xmlTypeName, {} },
            // Label's own (dsp/Delay, dsp/Filter): Tracktion's delay has no time to set, and its filter only
            // cuts highs. Songs that have those keep them.
            { { "delay", "Delay" }, DelayEffect::xmlTypeName, {} },
            // Label's own (dsp/Modulation): Tracktion's keep their settings outside automatable parameters.
            { { "chorus", "Chorus" }, ChorusEffect::xmlTypeName, { { "width", 0.5f } } },
            { { "phaser", "Phaser" }, PhaserEffect::xmlTypeName, {} },
            // Label's own DSP (dsp/Dynamics).
            { { "gate", "Gate" }, GateEffect::xmlTypeName, {} },
            { { "deesser", "De-esser" }, DeEsserEffect::xmlTypeName, {} },
            { { "saturation", "Saturation" }, SaturationEffect::xmlTypeName, {} },
            { { "filter", "Filter" }, FilterEffect::xmlTypeName, {} },
            { { "pitch", "Pitch Shift" }, te::PitchShiftPlugin::xmlTypeName, {} },
            { { "chords", "Chords", true }, ChordsPlugin::xmlTypeName, {} },
            { { "arpeggiator", "Arpeggiator", true }, ArpeggiatorPlugin::xmlTypeName, {} },
        };
        return list;
    }

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [key, value] : fields)
            o->setProperty (key, value);
        return juce::var (o);
    }
}

void registerBuiltIns (te::Engine& engine)
{
    engine.getPluginManager().createBuiltInType<EqEffect>();           // in place of Tracktion's (patch 0020)
    engine.getPluginManager().createBuiltInType<LimiterPlugin>();
    engine.getPluginManager().createBuiltInType<ChorusEffect>();
    engine.getPluginManager().createBuiltInType<PhaserEffect>();
    engine.getPluginManager().createBuiltInType<GateEffect>();
    engine.getPluginManager().createBuiltInType<CompressorEffect>();
    engine.getPluginManager().createBuiltInType<DelayEffect>();
    engine.getPluginManager().createBuiltInType<FilterEffect>();
    engine.getPluginManager().createBuiltInType<DeEsserEffect>();
    engine.getPluginManager().createBuiltInType<SaturationEffect>();
    engine.getPluginManager().createBuiltInType<ChordsPlugin>();
    engine.getPluginManager().createBuiltInType<ArpeggiatorPlugin>();  // on notes, before an instrument (isMidi)
    engine.getPluginManager().createBuiltInType<DrumSampler>();        // an instrument (daw/Instruments)
    engine.getPluginManager().createBuiltInType<Sampler>();            // another
    engine.getPluginManager().createBuiltInType<SynthInstrument>();    // in place of Tracktion's (patch 0020)
    engine.getPluginManager().createBuiltInType<PluckedInstrument>();  // koto, shamisen, biwa
    engine.getPluginManager().createBuiltInType<FluteInstrument>();    // shakuhachi, shinobue
    engine.getPluginManager().createBuiltInType<ChannelInputPlugin>(); // trim and phase invert (daw/Channel)
    engine.getPluginManager().createBuiltInType<VocalPlugin>(); // a Vocal track's voice (Vocals.h)
}

const std::vector<EffectType>& list()
{
    static const std::vector<EffectType> types = []
    {
        std::vector<EffectType> t;
        for (const auto& d : definitions())
            t.push_back (d.type);
        return t;
    }();
    return types;
}

te::Plugin::Ptr create (te::Edit& edit, const juce::String& id)
{
    for (const auto& d : definitions())
    {
        if (id != d.type.id)
            continue;

        auto plugin = edit.getPluginCache().createNewPlugin (d.tracktionType, {});

        if (plugin == nullptr)
            return {};

        for (const auto& [param, value] : d.settings)
            setParameter (*plugin, param, value);

        // Label's name for the effect (e.g. "Limiter" rather than "Compressor").
        plugin->state.setProperty ("labelName", d.type.name, nullptr);
        return plugin;
    }

    return {};
}

bool isMidi (te::Plugin& plugin)
{
    return dynamic_cast<ArpeggiatorPlugin*> (&plugin) != nullptr || dynamic_cast<ChordsPlugin*> (&plugin) != nullptr;
}

void letGoOfNotes (te::AudioTrack& track)
{
    for (auto* p : track.pluginList)
        if (p->isSynth() || isMidi (*p))
            p->midiPanic();
}

juce::String nameOf (te::Plugin& plugin)
{
    const auto labelName = plugin.state.getProperty ("labelName").toString();
    if (labelName.isNotEmpty())
        return labelName;

    // Tracktion calls it 4OSC, which says nothing to someone looking for the track's sound.
    return dynamic_cast<te::FourOscPlugin*> (&plugin) != nullptr ? juce::String ("Synth") : plugin.getName();
}

juce::var describe (te::Plugin& plugin)
{
    juce::Array<juce::var> params;
    auto* externalPlugin = dynamic_cast<te::ExternalPlugin*> (&plugin);
    const auto external = externalPlugin != nullptr;
    auto* isolated = external ? dynamic_cast<isolation::IsolatedPlugin*> (externalPlugin->getAudioPluginInstance()) : nullptr;

    // Third-party plugins can have hundreds of parameters and come with their own window,
    // so only built-in effects list their parameters for Label's generic editor.
    if (! external)
    for (auto* p : plugin.getAutomatableParameters())
    {
        const auto range = p->getValueRange();
        params.add (object ({ { "id", p->paramID },
                              { "name", p->getParameterName() },
                              { "value", p->getCurrentValue() },
                              { "min", range.getStart() },
                              { "max", range.getEnd() },
                              // A range that rises slowly at first (seconds): the slider follows it.
                              { "skew", juce::exactlyEqual (p->valueRange.skew, 1.0f) ? juce::var() : juce::var (p->valueRange.skew) },
                              { "text", p->getCurrentValueAsStringWithLabel() } }));
    }


    // The drum sampler's pads (dsp/DrumPads): "own" when a file of the user's is on it.
    juce::var pads, kit;
    if (auto* drums = dynamic_cast<DrumSampler*> (&plugin))
    {
        juce::Array<juce::var> all;
        for (const auto& k : drums::kits())
            all.add (object ({ { "id", k.id }, { "name", k.name } }));
        kit = object ({ { "id", drums->kit() }, { "all", all } });
    }
    if (auto* drums = dynamic_cast<DrumSampler*> (&plugin))
        for (const auto& p : drums->pads())
            pads.append (object ({ { "note", p.note },
                                   { "name", p.name },
                                   { "own", p.file.isNotEmpty() },
                                   { "missing", drums->isMissing (p) },
                                   { "length", p.file.isEmpty() ? 0.0 : te::AudioFile (plugin.engine, drums::fileOf (p, drums->bundle())).getLength() },
                                   { "start", p.start },
                                   { "end", p.end },
                                   { "gain", p.gainDb },
                                   { "pan", p.pan },
                                   { "tune", p.tune },
                                   { "decay", p.decay },
                                   { "choke", p.choke },
                                   { "held", p.held } }));

    // The sampler's recording and how it plays (dsp/Sampler); the session adds its waveform.
    juce::var sound;
    if (auto* sampler = dynamic_cast<Sampler*> (&plugin))
    {
        const auto s = sampler->sound();
        sound = object ({ { "name", s.name },
                          { "loaded", s.file.isNotEmpty() },
                          { "missing", sampler->fileMissing() },
                          { "length", s.length },
                          { "root", s.root },
                          { "start", s.start },
                          { "end", s.end },
                          { "loop", s.loop },
                          { "loopStart", s.loopStart },
                          { "loopEnd", s.loopEnd },
                          { "oneShot", s.oneShot } });
    }

    return object ({ { "id", plugin.itemID.toString() },
                     { "type", plugin.getPluginType() },
                     { "name", nameOf (plugin) },
                     { "enabled", plugin.isEnabled() },
                     // A sidechain key (mixing step 3): which track drives it ("" none), and which
                     // can; absent for an effect without a key input.
                     { "key", sidechain::hasKey (plugin) ? juce::var (sidechain::keyOf (plugin) != nullptr ? sidechain::keyOf (plugin)->itemID.toString() : juce::String()) : juce::var() },
                     { "keySources", [&]
                       {
                           juce::Array<juce::var> ids;
                           for (auto* t : sidechain::keySources (plugin))
                               ids.add (t->itemID.toString());
                           return sidechain::hasKey (plugin) ? juce::var (ids) : juce::var();
                       }() },
                     { "instrument", plugin.isSynth() }, // the track's sound: it stays first
                     { "midi", isMidi (plugin) },        // an effect on its notes, before it
                     { "external", external },
                     // Third-party plugins run in a helper (crash protection) unless switched to
                     // run inside Label; a crashed one is silent until reloaded.
                     { "isolated", isolated != nullptr },
                     { "crashed", isolated != nullptr && isolated->hasCrashed() },
                     // Not on this computer (or it wouldn't start): a silent placeholder.
                     { "absent", external && externalPlugin->getAudioPluginInstance() == nullptr },
                     { "pads", pads }, // absent but for the drum sampler
                     { "kit", kit },   // the same
                     { "sound", sound }, // absent but for the sampler
                     { "synth", synth::describe (plugin) }, // absent but for the synth
                     { "params", params } });
}

juce::var reductions (te::Edit& edit)
{
    juce::DynamicObject::Ptr found;
    const auto look = [&] (te::PluginList& list)
    {
        for (auto* p : list)
            if (auto* reduces = dynamic_cast<GainReduction*> (p))
                if (const auto db = reduces->takeReductionDb(); db < -0.05f)
                {
                    if (found == nullptr)
                        found = new juce::DynamicObject();
                    found->setProperty (p->itemID.toString(), std::round (db * 10.0f) / 10.0f);
                }
    };

    for (auto* track : te::getAudioTracks (edit))
        look (track->pluginList);
    look (edit.getMasterPluginList());
    return found != nullptr ? juce::var (found.get()) : juce::var();
}

bool setParameter (te::Plugin& plugin, const juce::String& paramId, float value)
{
    if (auto param = plugin.getAutomatableParameterByID (paramId))
    {
        const auto range = param->getValueRange();
        param->setParameter (juce::jlimit (range.getStart(), range.getEnd(), value), juce::sendNotificationSync);
        return true;
    }

    return false;
}

} // namespace label::effects
