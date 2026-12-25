#include "daw/Markers.h"

#include <algorithm>
#include <cmath>

namespace label::markers
{

namespace
{
    const juce::Identifier listId ("labelMarkers");

    constexpr double maxBeat = 1.0e6;

    juce::String cleanName (juce::String name)
    {
        // One line, no control characters, trimmed and cut.
        juce::String out;
        for (auto c : name.replaceCharacters ("\r\n\t", "   "))
            if (c >= 0x20 && c != 0x7f)
                out += juce::String::charToString (c);
        return out.substring (0, maxNameLength).trim();
    }

    juce::String cleanColour (const juce::String& colour)
    {
        return colours().contains (colour) ? colour : juce::String();
    }

    bool validBeat (double beat)
    {
        return std::isfinite (beat) && beat >= 0 && beat <= maxBeat;
    }

    std::vector<Marker> read (const te::Edit& edit)
    {
        std::vector<Marker> out;
        const auto parsed = juce::JSON::parse (edit.state.getProperty (listId).toString());

        if (auto* items = parsed.getArray())
            for (const auto& m : *items)
                out.push_back ({ m["id"].toString(), (double) m["beat"], m["name"].toString(), m["colour"].toString() });

        std::stable_sort (out.begin(), out.end(), [] (const Marker& a, const Marker& b) { return a.beat < b.beat; });
        return out;
    }

    void write (te::Edit& edit, const std::vector<Marker>& list, juce::UndoManager* um)
    {
        if (list.empty())
        {
            edit.state.removeProperty (listId, um);
            return;
        }

        juce::Array<juce::var> items;
        for (const auto& m : list)
        {
            juce::DynamicObject::Ptr o = new juce::DynamicObject();
            o->setProperty ("id", m.id);
            o->setProperty ("beat", m.beat);
            o->setProperty ("name", m.name);
            if (m.colour.isNotEmpty())
                o->setProperty ("colour", m.colour);
            items.add (juce::var (o.get()));
        }

        edit.state.setProperty (listId, juce::JSON::toString (items, true), um);
    }

    juce::String nextId (const std::vector<Marker>& list)
    {
        int highest = 0;
        for (const auto& m : list)
            if (m.id.startsWith ("m"))
                highest = std::max (highest, m.id.substring (1).getIntValue());
        return "m" + juce::String (highest + 1);
    }

    juce::String defaultName (const std::vector<Marker>& list)
    {
        for (int n = 1;; ++n)
        {
            const auto name = "Marker " + juce::String (n);
            if (std::none_of (list.begin(), list.end(), [&] (const Marker& m) { return m.name == name; }))
                return name;
        }
    }

    /** Another marker within the minimum gap of a beat (other than `except`). */
    bool crowded (const std::vector<Marker>& list, double beat, const juce::String& except = {})
    {
        return std::any_of (list.begin(), list.end(), [&] (const Marker& m)
                            { return m.id != except && std::abs (m.beat - beat) < minGapBeats; });
    }

    std::vector<Marker>::iterator find (std::vector<Marker>& list, const juce::String& id)
    {
        return std::find_if (list.begin(), list.end(), [&] (const Marker& m) { return m.id == id; });
    }

    const juce::String gone = "That marker no longer exists.";
    const juce::String tooClose = "There's already a marker there.";
}

namespace
{
    constexpr juce::uint32 shades[] { 0xffe5484d, 0xfff0783c, 0xffe8b931, 0xff46a758, 0xff12a594, 0xff3e8ef0, 0xff9a5cd0, 0xffd6409f };
}

juce::Colour shadeOf (const juce::String& colour)
{
    const auto index = colours().indexOf (colour);
    return juce::Colour (index >= 0 ? shades[index] : 0xff8b8b95u);
}

juce::String nearestTo (juce::Colour wanted)
{
    if (wanted.getSaturation() < 0.15f)
        return {};
    juce::String nearest;
    auto least = 1.0e9;
    for (int i = 0; i < colours().size(); ++i)
    {
        const juce::Colour shade (shades[i]);
        const auto r = (double) shade.getRed() - wanted.getRed(), g = (double) shade.getGreen() - wanted.getGreen(), b = (double) shade.getBlue() - wanted.getBlue();
        if (const auto distance = r * r + g * g + b * b; distance < least)
        {
            least = distance;
            nearest = colours()[i];
        }
    }
    return nearest;
}

const juce::StringArray& colours()
{
    static const juce::StringArray list { "red", "orange", "yellow", "green", "teal", "blue", "purple", "pink" };
    return list;
}

std::vector<Marker> listOf (const te::Edit& edit)
{
    return read (edit);
}

double timeOf (const te::Edit& edit, const Marker& m)
{
    return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (m.beat)).inSeconds();
}

juce::var describe (const te::Edit& edit)
{
    juce::Array<juce::var> items;

    for (const auto& m : read (edit))
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("id", m.id);
        o->setProperty ("beat", m.beat);
        o->setProperty ("time", timeOf (edit, m));
        o->setProperty ("name", m.name);
        o->setProperty ("colour", m.colour);
        items.add (juce::var (o.get()));
    }

    return items;
}

void setAll (te::Edit& edit, std::vector<Marker> list, juce::UndoManager* um)
{
    std::vector<Marker> kept;
    juce::StringArray ids;

    std::stable_sort (list.begin(), list.end(), [] (const Marker& a, const Marker& b) { return a.beat < b.beat; });

    for (auto m : list)
    {
        if ((int) kept.size() >= maxMarkers || ! validBeat (m.beat) || crowded (kept, m.beat))
            continue;

        m.name = cleanName (m.name);
        m.colour = cleanColour (m.colour);
        kept.push_back (m);
    }

    // Ids: kept when they are new-style and unique, otherwise replaced.
    for (auto& m : kept)
    {
        if (! m.id.startsWith ("m") || m.id.substring (1).getIntValue() <= 0 || ids.contains (m.id))
            m.id = {};
        else
            ids.add (m.id);
    }
    for (auto& m : kept)
        if (m.id.isEmpty())
        {
            m.id = nextId (kept);
            ids.add (m.id);
        }
    for (auto& m : kept)
        if (m.name.isEmpty())
            m.name = defaultName (kept);

    write (edit, kept, um);
}

juce::String add (te::Edit& edit, double beat, juce::String name, juce::String colour, juce::String* madeId)
{
    auto list = read (edit);

    if (! validBeat (beat))
        return "A marker has to be inside the song.";
    if ((int) list.size() >= maxMarkers)
        return "A song can have up to " + juce::String (maxMarkers) + " markers.";
    if (crowded (list, beat))
        return tooClose;
    if (colour.isNotEmpty() && ! colours().contains (colour))
        return "Unknown marker colour.";

    name = cleanName (name);
    Marker m { nextId (list), beat, name.isEmpty() ? defaultName (list) : name, colour };
    list.push_back (m);
    std::stable_sort (list.begin(), list.end(), [] (const Marker& a, const Marker& b) { return a.beat < b.beat; });
    write (edit, list, &edit.getUndoManager());

    if (madeId != nullptr)
        *madeId = m.id;
    return {};
}

juce::String rename (te::Edit& edit, const juce::String& id, juce::String name)
{
    auto list = read (edit);
    const auto it = find (list, id);

    if (it == list.end())
        return gone;

    name = cleanName (name);
    if (name.isEmpty())
        return "A marker needs a name.";
    if (name == it->name)
        return {};

    it->name = name;
    write (edit, list, &edit.getUndoManager());
    return {};
}

juce::String recolour (te::Edit& edit, const juce::String& id, const juce::String& colour)
{
    auto list = read (edit);
    const auto it = find (list, id);

    if (it == list.end())
        return gone;
    if (colour.isNotEmpty() && ! colours().contains (colour))
        return "Unknown marker colour.";
    if (colour == it->colour)
        return {};

    it->colour = colour;
    write (edit, list, &edit.getUndoManager());
    return {};
}

juce::String move (te::Edit& edit, const juce::String& id, double beat)
{
    auto list = read (edit);
    const auto it = find (list, id);

    if (it == list.end())
        return gone;
    if (! validBeat (beat))
        return "A marker has to be inside the song.";
    if (crowded (list, beat, id))
        return tooClose;
    if (std::abs (beat - it->beat) < 1.0e-9)
        return {};

    it->beat = beat;
    std::stable_sort (list.begin(), list.end(), [] (const Marker& a, const Marker& b) { return a.beat < b.beat; });
    write (edit, list, &edit.getUndoManager());
    return {};
}

juce::String remove (te::Edit& edit, const juce::String& id)
{
    auto list = read (edit);
    const auto it = find (list, id);

    if (it == list.end())
        return gone;

    list.erase (it);
    write (edit, list, &edit.getUndoManager());
    return {};
}

} // namespace label::markers
