#include "daw/BuiltInPresets.h"
#include "dsp/Arpeggiator.h"
#include "dsp/Chords.h"
#include "dsp/Compressor.h"
#include "dsp/Delay.h"
#include "dsp/Dynamics.h"
#include "dsp/Filter.h"
#include "dsp/Limiter.h"
#include "dsp/Modulation.h"

#include <map>

namespace label::presets
{

namespace
{
    // The EQ's parameters by what they are: Tracktion's ids say "pass" for its shelves.
    constexpr const char *lowHz = "Low-pass freq", *low = "Low-pass gain", *lowQ = "Low-pass Q", *bellHz = "Mid freq 1", *bell = "Mid gain 1", *bellQ = "Mid Q 1",
                         *upperHz = "Mid freq 2", *upper = "Mid gain 2", *upperQ = "Mid Q 2", *highHz = "High-pass freq", *high = "High-pass gain", *highQ = "High-pass Q";

    using List = std::vector<BuiltIn>;

    const std::map<juce::String, List>& all()
    {
        static const std::map<juce::String, List> lists {
            { te::EqualiserPlugin::xmlTypeName, {
                { "Clear vocal", { { lowHz, 120 }, { low, -5 }, { bellHz, 300 }, { bell, -2.5f }, { bellQ, 1 }, { upperHz, 3500 }, { upper, 2.5f }, { upperQ, 0.8f }, { highHz, 11000 }, { high, 2.5f } } },
                { "Warm vocal", { { lowHz, 200 }, { low, 2 }, { bellHz, 900 }, { bell, -1.5f }, { bellQ, 1 }, { upperHz, 3000 }, { upper, -1.5f }, { upperQ, 1 }, { highHz, 12000 }, { high, 1 } } },
                { "Make room for the vocal", { { bellHz, 400 }, { bell, -1.5f }, { bellQ, 0.8f }, { upperHz, 2500 }, { upper, -3.5f }, { upperQ, 0.8f } } },
                { "Deep kick", { { lowHz, 70 }, { low, 4 }, { bellHz, 350 }, { bell, -5 }, { bellQ, 1 }, { upperHz, 4000 }, { upper, 3 }, { upperQ, 1 } } },
                { "Snappy snare", { { lowHz, 100 }, { low, -6 }, { bellHz, 200 }, { bell, 2 }, { bellQ, 1.2f }, { upperHz, 5000 }, { upper, 3.5f }, { upperQ, 0.8f } } },
                { "Bass on small speakers", { { lowHz, 50 }, { low, -3 }, { bellHz, 250 }, { bell, -2 }, { bellQ, 1 }, { upperHz, 900 }, { upper, 4 }, { upperQ, 0.8f } } },
                { "Less mud", { { bellHz, 280 }, { bell, -4 }, { bellQ, 0.9f } } },
                { "Brighter", { { highHz, 8000 }, { high, 3.5f } } },
                { "Telephone", { { lowHz, 500 }, { low, -20 }, { lowQ, 0.7f }, { bellHz, 1500 }, { bell, 6 }, { bellQ, 0.8f }, { highHz, 3000 }, { high, -20 }, { highQ, 0.7f } } },
            } },
            { CompressorEffect::xmlTypeName, {
                { "Even vocal", { { "threshold", -24 }, { "ratio", 3 }, { "attack", 8 }, { "release", 120 }, { "knee", 8 }, { "output", 8 } } },
                { "Vocal up front", { { "threshold", -28 }, { "ratio", 6 }, { "attack", 3 }, { "release", 90 }, { "knee", 6 }, { "output", 13 } } },
                { "Punchy drums", { { "threshold", -20 }, { "ratio", 4 }, { "attack", 30 }, { "release", 90 }, { "knee", 4 }, { "output", 6 } } },
                { "Crushed drums, blended in", { { "threshold", -38 }, { "ratio", 10 }, { "attack", 1 }, { "release", 80 }, { "output", 18 }, { "mix", 0.35f } } },
                { "Steady bass", { { "threshold", -26 }, { "ratio", 5 }, { "attack", 15 }, { "release", 150 }, { "output", 11 } } },
                { "Glue for a bus", { { "threshold", -18 }, { "ratio", 2 }, { "attack", 30 }, { "release", 250 }, { "knee", 10 }, { "output", 3.5f }, { "lowCut", 100 } } },
                { "Duck under its key", { { "threshold", -34 }, { "ratio", 8 }, { "attack", 2 }, { "release", 200 } } },
            } },
            { LimiterPlugin::xmlTypeName, {
                { "For streaming", { { "ceiling", -1 }, { "release", 120 } } },
                { "As loud as a CD", { { "ceiling", -0.3f }, { "release", 120 } } },
                { "Fast, for drums", { { "ceiling", -1 }, { "release", 40 } } },
            } },
            // Wet 0.333 and dry 0.5 are 0 dB. "On a bus": only the reverb, the track itself is heard from its own strip.
            { te::ReverbPlugin::xmlTypeName, {
                { "Small room", { { "room size", 0.2f }, { "damping", 0.6f }, { "wet level", 0.1f }, { "width", 0.7f } } },
                { "Plate for a vocal", { { "room size", 0.55f }, { "damping", 0.15f }, { "wet level", 0.1f } } },
                { "Concert hall", { { "room size", 0.8f }, { "damping", 0.45f }, { "wet level", 0.12f } } },
                { "Cathedral", { { "room size", 0.96f }, { "damping", 0.25f }, { "wet level", 0.15f } } },
                { "Room on a bus", { { "room size", 0.3f }, { "damping", 0.55f }, { "dry level", 0 } } },
                { "Hall on a bus", { { "room size", 0.8f }, { "damping", 0.45f }, { "dry level", 0 } } },
            } },
            { DelayEffect::xmlTypeName, {
                { "Slapback", { { "sync", 0 }, { "time", 110 }, { "feedback", 0 }, { "mix", 0.25f } } },
                { "Eighth notes", { { "note", 5 }, { "feedback", 0.35f }, { "mix", 0.22f } } },
                { "Dotted eighths, side to side", { { "note", 7 }, { "feedback", 0.45f }, { "pingPong", 1 }, { "mix", 0.25f } } },
                { "Quarter-note throw", { { "note", 8 }, { "feedback", 0.55f }, { "lowCut", 300 }, { "highCut", 4000 }, { "mix", 0.3f } } },
                { "Dub", { { "note", 7 }, { "feedback", 0.75f }, { "lowCut", 250 }, { "highCut", 2200 }, { "mix", 0.35f } } },
                { "Echo on a bus", { { "note", 8 }, { "feedback", 0.4f }, { "mix", 1 } } },
            } },
            { ChorusEffect::xmlTypeName, {
                { "A little wider", { { "rate", 0.5f }, { "depth", 0.2f }, { "delay", 9 }, { "mix", 0.3f } } },
                { "Rich", { { "rate", 0.8f }, { "depth", 0.45f }, { "delay", 12 }, { "mix", 0.5f } } },
                { "Vibrato", { { "rate", 5 }, { "depth", 0.15f }, { "delay", 5 }, { "mix", 1 } } },
                { "Flanger", { { "rate", 0.2f }, { "depth", 0.6f }, { "delay", 2 }, { "feedback", 0.65f }, { "mix", 0.5f } } },
            } },
            { PhaserEffect::xmlTypeName, {
                { "Slow sweep", { { "rate", 0.12f }, { "depth", 0.8f }, { "feedback", 0.5f } } },
                { "Electric piano", { { "rate", 0.6f }, { "depth", 0.5f }, { "centre", 900 }, { "feedback", 0.25f }, { "mix", 0.4f } } },
                { "Fast swirl", { { "rate", 4 }, { "depth", 0.5f }, { "feedback", 0.3f }, { "mix", 0.45f } } },
            } },
            { GateEffect::xmlTypeName, {
                { "Between vocal lines", { { "threshold", -45 }, { "attack", 1 }, { "hold", 150 }, { "release", 250 }, { "range", -18 } } },
                { "Tight drums", { { "threshold", -32 }, { "attack", 0.2f }, { "hold", 30 }, { "release", 60 }, { "range", -60 } } },
                { "Quieter background", { { "threshold", -50 }, { "attack", 3 }, { "hold", 200 }, { "release", 400 }, { "range", -10 } } },
            } },
            { DeEsserEffect::xmlTypeName, {
                { "Gentle", { { "frequency", 6500 }, { "threshold", -28 }, { "range", -6 } } },
                { "Strong", { { "frequency", 6000 }, { "threshold", -34 }, { "range", -14 } } },
                { "Low voice", { { "frequency", 5000 }, { "threshold", -30 }, { "range", -8 } } },
                { "High voice", { { "frequency", 7500 }, { "threshold", -30 }, { "range", -8 } } },
            } },
            { SaturationEffect::xmlTypeName, {
                { "Warmth", { { "drive", 4 } } },
                { "Thicker", { { "drive", 10 }, { "output", 1 } } },
                { "Crunch", { { "drive", 20 }, { "output", 4 } } },
            } },
            { FilterEffect::xmlTypeName, {
                { "Cut the rumble", { { "kind", 1 }, { "cutoff", 90 } } },
                { "Next door", { { "kind", 0 }, { "cutoff", 600 } } },
                { "Underwater", { { "kind", 0 }, { "cutoff", 350 }, { "resonance", 0.35f } } },
                { "Old radio", { { "kind", 2 }, { "cutoff", 1500 }, { "slope", 0 } } },
            } },
            { ChordsPlugin::xmlTypeName, {
                { "One finger, with a bass note", { { "chord", 0 }, { "shape", 3 }, { "bass", 1 } } },
                { "Soft sevenths", { { "chord", 1 }, { "shape", 3 }, { "strum", 0.04f } } },
                { "Strummed", { { "chord", 0 }, { "shape", 0 }, { "bass", 1 }, { "strum", 0.09f } } },
                { "Power chords", { { "chord", 11 }, { "shape", 0 }, { "bass", 1 } } },
                { "Octaves", { { "chord", 12 } } },
            } },
            { ArpeggiatorPlugin::xmlTypeName, {
                { "Repeat the notes, 1/16", { { "order", 5 }, { "rate", 5 }, { "gate", 0.5f } } },
                { "Repeat the notes, 1/8", { { "order", 5 }, { "rate", 3 }, { "gate", 0.5f } } },
                { "Rising, two octaves", { { "order", 0 }, { "rate", 5 }, { "octaves", 2 } } },
                { "Up and down, triplets", { { "order", 2 }, { "rate", 4 }, { "octaves", 2 }, { "gate", 0.7f } } },
                { "Falling, slow", { { "order", 1 }, { "rate", 3 }, { "gate", 0.9f } } },
                { "Sparkle", { { "order", 4 }, { "rate", 5 }, { "octaves", 3 }, { "gate", 0.4f } } },
            } },
        };
        return lists;
    }
}

const std::vector<BuiltIn>& builtInsFor (te::Plugin& plugin)
{
    static const List none;
    const auto found = all().find (plugin.getPluginType());
    return found != all().end() ? found->second : none;
}

juce::StringArray builtInNames (te::Plugin& plugin)
{
    juce::StringArray names;
    for (const auto& preset : builtInsFor (plugin))
        names.add (preset.name);
    return names;
}

std::vector<std::pair<juce::String, float>> builtInValues (te::Plugin& plugin, const juce::String& name)
{
    for (const auto& preset : builtInsFor (plugin))
    {
        if (name != preset.name)
            continue;

        std::vector<std::pair<juce::String, float>> values;

        for (auto* param : plugin.getAutomatableParameters())
        {
            const auto given = std::find_if (preset.values.begin(), preset.values.end(), [&] (const auto& v) { return param->paramID == v.first; });

            if (given != preset.values.end())
                values.emplace_back (param->paramID, given->second);
            else if (const auto usual = param->getDefaultValue())
                values.emplace_back (param->paramID, *usual);
        }

        return values;
    }

    return {};
}

} // namespace label::presets
