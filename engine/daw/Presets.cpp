#include "daw/Presets.h"

#include "daw/AppFolders.h"
#include "daw/Automation.h"
#include "daw/Templates.h"

namespace label::presets
{

namespace
{
    const juce::Identifier presetTag ("LABELPRESET"), pluginKey ("plugin");
    constexpr const char* extension = ".labelpreset";

    /** What kind of plugin this is, as a preset records it: a third-party plugin's format,
        maker and name (its presets are its own data, for that plugin), or a built-in's type. */
    juce::String kindOf (te::Plugin& plugin)
    {
        if (auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin))
            return external->desc.manufacturerName + " " + external->desc.name + " (" + external->desc.pluginFormatName + ")";

        return "Label " + plugin.getPluginType();
    }

    bool isExternal (te::Plugin& plugin) { return dynamic_cast<te::ExternalPlugin*> (&plugin) != nullptr; }

    /** Properties of a built-in's state that belong to this one copy, not to its settings. */
    bool belongsToThisCopy (const juce::Identifier& property)
    {
        static const juce::Array<juce::Identifier> own { te::IDs::id, te::IDs::type, te::IDs::enabled, te::IDs::windowX,
                                                         te::IDs::windowY, te::IDs::windowPos, juce::Identifier ("labelName") };
        return own.contains (property);
    }

    juce::File fileFor (te::Plugin& plugin, const juce::String& name)
    {
        const auto clean = templates::cleanName (name);
        return clean.isEmpty() ? juce::File() : folderFor (plugin).getChildFile (clean + extension);
    }
}

juce::File folderFor (te::Plugin& plugin)
{
    return localDataFolder().getChildFile ("Presets").getChildFile (templates::cleanName (kindOf (plugin)));
}

juce::StringArray list (te::Plugin& plugin)
{
    juce::StringArray names;

    for (const auto& file : folderFor (plugin).findChildFiles (juce::File::findFiles, false, juce::String ("*") + extension))
        names.add (file.getFileNameWithoutExtension());

    names.sortNatural();
    return names;
}

juce::ValueTree settingsOf (te::Plugin& plugin)
{
    // 4OSC's own flush rewrites its modulation matrix through the undo manager every time (see
    // ProjectFormat): its parameters are written by the base class flush.
    if (dynamic_cast<te::FourOscPlugin*> (&plugin) != nullptr)
        plugin.te::Plugin::flushPluginStateToValueTree();
    else
        plugin.flushPluginStateToValueTree();

    // The values the user set, not where automation has them now; no curves.
    const auto stable = automation::stableStateOf (plugin);
    juce::ValueTree settings (stable.getType());

    for (int i = 0; i < stable.getNumProperties(); ++i)
    {
        const auto property = stable.getPropertyName (i);

        // A third-party plugin's settings are its own data; the rest describes this copy of it.
        if (isExternal (plugin) ? property == te::IDs::state : ! belongsToThisCopy (property))
            settings.setProperty (property, stable[property], nullptr);
    }

    return settings;
}

juce::Result save (te::Plugin& plugin, const juce::String& name, bool overwrite)
{
    const auto file = fileFor (plugin, name);

    if (file == juce::File())
        return juce::Result::fail ("Give the preset a name.");

    if (file.exists() && ! overwrite)
        return juce::Result::fail ("exists:A preset named " + file.getFileNameWithoutExtension() + " already exists.");

    if (! file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Label couldn't make the folder " + file.getParentDirectory().getFullPathName() + ".");

    juce::ValueTree preset (presetTag);
    preset.setProperty (pluginKey, kindOf (plugin), nullptr);
    preset.appendChild (settingsOf (plugin), nullptr);

    const auto xml = preset.createXml();

    if (xml == nullptr || ! xml->writeTo (file))
        return juce::Result::fail ("Label couldn't write " + file.getFullPathName() + ".");

    return juce::Result::ok();
}

juce::Result remove (te::Plugin& plugin, const juce::String& name)
{
    const auto file = fileFor (plugin, name);

    if (file == juce::File() || ! file.existsAsFile())
        return juce::Result::fail ("There's no preset named " + name + ".");

    return file.deleteFile() ? juce::Result::ok() : juce::Result::fail ("Label couldn't delete " + file.getFullPathName() + ".");
}

juce::ValueTree load (te::Plugin& plugin, const juce::String& name)
{
    const auto file = fileFor (plugin, name);

    if (file == juce::File() || ! file.existsAsFile())
        return {};

    const auto xml = juce::XmlDocument::parse (file);
    const auto preset = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();

    if (! preset.hasType (presetTag) || preset[pluginKey].toString() != kindOf (plugin) || preset.getNumChildren() != 1)
        return {};

    return preset.getChild (0);
}

void apply (te::Plugin& plugin, const juce::ValueTree& settings)
{
    auto state = plugin.state;

    if (isExternal (plugin))
    {
        // Its data goes back into the song and into the plugin itself (it doesn't reload when
        // the song's copy changes).
        if (! settings.hasProperty (te::IDs::state))
            return;

        state.setProperty (te::IDs::state, settings[te::IDs::state], nullptr);
        plugin.restorePluginStateFromValueTree (state);
        return;
    }

    // Parameters the settings don't mention go to their defaults (a preset saved before a
    // parameter was ever moved doesn't list it). Found first, while their properties exist.
    for (auto* param : plugin.getAutomatableParameters())
        if (const auto property = automation::propertyOf (*param); property && ! settings.hasProperty (*property))
            if (const auto byDefault = param->getDefaultValue())
                state.setProperty (*property, *byDefault, nullptr);

    for (int i = 0; i < settings.getNumProperties(); ++i)
        if (const auto property = settings.getPropertyName (i); ! belongsToThisCopy (property))
            state.setProperty (property, settings[property], nullptr);

    // A parameter reads its attached value again only when told (as in daw/Channel).
    for (auto* param : plugin.getAutomatableParameters())
        param->updateFromAttachedValue();
}

} // namespace label::presets
