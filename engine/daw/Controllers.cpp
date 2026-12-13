#include "daw/Controllers.h"

#include <cmath>
#include <map>

namespace label::controllers
{

namespace
{
    constexpr auto pitchBendType = te::MidiControllerEvent::pitchWheelType;

    // Tracktion keeps a CC's value 7 bits up (0..127 << 7) and pitch bend as 0..16383 (8192 = centre).
    int toTracktion (int type, double value)
    {
        if (type == pitchBendType)
            return juce::jlimit (0, 16383, (int) std::lround (value) + 8192);
        return juce::jlimit (0, 127, (int) std::lround (value)) << 7;
    }

    int fromTracktion (int type, int value)
    {
        if (type == pitchBendType)
            return juce::jlimit (0, 16383, value) - 8192;
        return juce::jlimit (0, 127, value >> 7);
    }
}

std::optional<int> typeOf (const juce::String& lane)
{
    if (lane == "pitchBend")
        return pitchBendType;

    if (lane.startsWith ("cc"))
    {
        const auto digits = lane.substring (2);
        if (digits.isNotEmpty() && digits.length() <= 3 && digits.containsOnly ("0123456789"))
            if (const auto n = digits.getIntValue(); n >= 0 && n <= 127)
                return n;
    }

    return std::nullopt;
}

juce::String laneOf (int type)
{
    if (type == pitchBendType)
        return "pitchBend";
    if (type >= 0 && type <= 127)
        return "cc" + juce::String (type);
    return {};
}

int valueOf (const te::MidiControllerEvent& e)
{
    return fromTracktion (e.getType(), e.getControllerValue());
}

juce::var toJson (const te::MidiClip& clip)
{
    return toJson (clip.getSequence());
}

juce::var toJson (const te::MidiList& sequence)
{
    std::map<juce::String, std::vector<std::pair<double, int>>> lanes;

    for (auto* e : sequence.getControllerEvents())
        if (const auto lane = laneOf (e->getType()); lane.isNotEmpty())
            lanes[lane].emplace_back (e->getBeatPosition().inBeats(), fromTracktion (e->getType(), e->getControllerValue()));

    if (lanes.empty())
        return {};

    auto* out = new juce::DynamicObject();
    for (auto& [lane, events] : lanes)
    {
        std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
        juce::Array<juce::var> flat;
        for (const auto& [beat, value] : events)
        {
            flat.add (beat);
            flat.add (value);
        }
        out->setProperty (lane, flat);
    }
    return juce::var (out);
}

juce::String check (const juce::String& lane, const juce::var& flat)
{
    if (! typeOf (lane).has_value())
        return "\"" + lane + "\" isn't a controller lane (say cc0 to cc127, or pitchBend).";

    if (flat.isVoid())
        return {};

    auto* values = flat.getArray();
    if (values == nullptr || values->size() % 2 != 0)
        return "Controller points are a flat list: beat, value, beat, value, ...";

    if (values->size() / 2 > maxEvents)
        return "A controller lane can hold " + juce::String (maxEvents) + " events.";

    return {};
}

juce::String setLane (te::MidiClip& clip, const juce::String& lane, const juce::var& flat, juce::UndoManager* um)
{
    return setLane (clip.getSequence(), lane, flat, um);
}

juce::String setLane (te::MidiList& sequence, const juce::String& lane, const juce::var& flat, juce::UndoManager* um)
{
    if (const auto error = check (lane, flat); error.isNotEmpty())
        return error;

    const auto type = typeOf (lane);
    auto* values = flat.getArray();

    // One event per beat (the last one given wins), in beat order.
    std::map<double, double> events;
    if (values != nullptr)
        for (int i = 0; i + 1 < values->size(); i += 2)
        {
            const auto beat = (double) (*values)[i];
            const auto value = (double) (*values)[i + 1];
            if (std::isfinite (beat) && std::isfinite (value) && beat >= 0)
                events[std::round (beat * 1.0e6) / 1.0e6] = value;
        }

    juce::Array<te::MidiControllerEvent*> old;
    for (auto* e : sequence.getControllerEvents())
        if (e->getType() == *type)
            old.add (e);
    for (auto* e : old)
        sequence.removeControllerEvent (*e, um);

    for (const auto& [beat, value] : events)
        sequence.addControllerEvent (tracktion::BeatPosition::fromBeats (beat), *type, toTracktion (*type, value), um);

    return {};
}

void setLanes (te::MidiClip& clip, const juce::var& lanes, juce::UndoManager* um)
{
    setLanes (clip.getSequence(), lanes, um);
}

void setLanes (te::MidiList& sequence, const juce::var& lanes, juce::UndoManager* um)
{
    if (auto* object = lanes.getDynamicObject())
        for (const auto& [name, flat] : object->getProperties())
            if (typeOf (name.toString()).has_value())
                setLane (sequence, name.toString(), flat, um);
}

} // namespace label::controllers
