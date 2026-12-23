#include "daw/MidiControl.h"
#include "daw/Automation.h"

namespace label::midicontrol
{

namespace
{
    // On the edit's state, one string: "key|channel|controller" lines. The keys hold ids of this
    // session: project.json names the parameters its own way (daw/ProjectFormat).
    const juce::Identifier linksId ("labelMidiControls");

    std::vector<Link> stored (const te::Edit& edit)
    {
        std::vector<Link> links;
        for (const auto& line : juce::StringArray::fromLines (edit.state[linksId].toString()))
        {
            const auto parts = juce::StringArray::fromTokens (line, "|", {});
            if (parts.size() == 3 && isUsable (parts[1].getIntValue(), parts[2].getIntValue()))
                links.push_back ({ parts[0], parts[1].getIntValue(), parts[2].getIntValue() });
        }
        return links;
    }
}

bool isUsable (int channel, int controller)
{
    return channel >= 1 && channel <= 16 && controller >= 0 && controller < 120;
}

std::vector<Link> linksOf (te::Edit& edit)
{
    auto links = stored (edit);
    links.erase (std::remove_if (links.begin(), links.end(), [&] (const Link& l) { return automation::find (edit, l.key) == nullptr; }), links.end());
    return links;
}

void link (te::Edit& edit, const juce::String& key, std::optional<std::pair<int, int>> to, juce::UndoManager* um)
{
    juce::StringArray lines;
    for (const auto& l : stored (edit))
        if (l.key != key)
            lines.add (l.key + "|" + juce::String (l.channel) + "|" + juce::String (l.controller));

    if (to.has_value() && isUsable (to->first, to->second))
        lines.add (key + "|" + juce::String (to->first) + "|" + juce::String (to->second));

    if (lines.isEmpty())
        edit.state.removeProperty (linksId, um);
    else
        edit.state.setProperty (linksId, lines.joinIntoString ("\n"), um);
}

float valueFor (te::AutomatableParameter& param, int value)
{
    value = juce::jlimit (0, 127, value);
    const auto place = value <= 64 ? (float) value / 128.0f : 0.5f + (float) (value - 64) / 126.0f;
    return param.valueRange.convertFrom0to1 (place);
}

juce::var describe (te::Edit& edit)
{
    juce::Array<juce::var> links;
    for (const auto& l : linksOf (edit))
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("key", l.key);
        o->setProperty ("channel", l.channel);
        o->setProperty ("controller", l.controller);
        links.add (juce::var (o));
    }
    return links;
}

} // namespace label::midicontrol
