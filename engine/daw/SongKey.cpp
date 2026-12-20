#include "daw/SongKey.h"

namespace label::songkey
{

namespace
{
    const juce::Identifier keyId ("labelKey");
}

const juce::StringArray& scales()
{
    static const juce::StringArray names { "Major", "Minor", "Harmonic minor", "Major pentatonic", "Minor pentatonic" };
    return names;
}

std::optional<Key> keyOf (const te::Edit& edit)
{
    // "root|scale", e.g. "9|Minor".
    const auto text = edit.state[keyId].toString();
    if (text.isEmpty())
        return std::nullopt;
    const Key key { text.upToFirstOccurrenceOf ("|", false, false).getIntValue(), text.fromFirstOccurrenceOf ("|", false, false) };
    if (check (key).isNotEmpty())
        return std::nullopt;
    return key;
}

juce::String check (const Key& key)
{
    if (key.root < 0 || key.root > 11)
        return "A key's root is a note from C (0) to B (11).";
    if (! scales().contains (key.scale))
        return "A key's scale is one of: " + scales().joinIntoString (", ") + ".";
    return {};
}

void setKey (te::Edit& edit, std::optional<Key> key, juce::UndoManager* undo)
{
    if (! key.has_value())
        edit.state.removeProperty (keyId, undo);
    else if (check (*key).isEmpty())
        edit.state.setProperty (keyId, juce::String (key->root) + "|" + key->scale, undo);
}

juce::var describe (const te::Edit& edit)
{
    const auto key = keyOf (edit);
    if (! key.has_value())
        return {};
    auto* object = new juce::DynamicObject();
    object->setProperty ("root", key->root);
    object->setProperty ("scale", key->scale);
    return juce::var (object);
}

} // namespace label::songkey
