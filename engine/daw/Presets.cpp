#include "daw/Presets.h"

#include "daw/AppFolders.h"
#include "daw/Automation.h"
#include "daw/DrumFiles.h"
#include "daw/Templates.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"

namespace label::presets
{

namespace
{
    const juce::Identifier presetTag ("LABELPRESET"), pluginKey ("plugin");
    constexpr const char* extension = ".labelpreset";

    /** What kind of plugin this is, as a preset records it: a third-party plugin's format,
        maker and name (its presets are its own data, for that plugin; the format first, so a
        long name cut to fit a folder name keeps it), or a built-in's type. */
    juce::String kindOf (te::Plugin& plugin)
    {
        if (auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin))
            return external->desc.pluginFormatName + " - " + external->desc.manufacturerName + " " + external->desc.name;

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

    /** A drum kit or a sampler: its files go with its presets. */
    bool playsFiles (te::Plugin& plugin)
    {
        return dynamic_cast<DrumSampler*> (&plugin) != nullptr || dynamic_cast<Sampler*> (&plugin) != nullptr;
    }

    /** Where a preset keeps those files. */
    juce::File samplesFor (const juce::File& preset)
    {
        return preset.getSiblingFile (preset.getFileNameWithoutExtension() + " samples");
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
    // A third-party plugin's settings are its own data, asked of it directly as Tracktion's
    // flush does, but without writing them into the song (that write goes through the undo
    // history: a nameless step each time). The rest of its state describes this copy of it.
    if (auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin))
    {
        juce::ValueTree settings (plugin.state.getType());

        if (auto* instance = external->getAudioPluginInstance())
        {
            juce::MemoryBlock chunk;
            instance->suspendProcessing (true);
            instance->getStateInformation (chunk);
            instance->suspendProcessing (false);

            if (chunk.getSize() > 0)
                settings.setProperty (te::IDs::state, chunk.toBase64Encoding(), nullptr);
        }

        return settings;
    }

    // A built-in keeps its settings in its state already: the values the user set (not where
    // automation has them now), no curves.
    const auto stable = automation::stableStateOf (plugin);
    juce::ValueTree settings (stable.getType());

    for (int i = 0; i < stable.getNumProperties(); ++i)
        if (const auto property = stable.getPropertyName (i); ! belongsToThisCopy (property))
            settings.setProperty (property, stable[property], nullptr);

    return settings;
}

bool hasSettings (te::Plugin& plugin, const juce::ValueTree& settings)
{
    return ! isExternal (plugin) || settings.hasProperty (te::IDs::state);
}

juce::Result save (te::Plugin& plugin, const juce::String& name, bool overwrite)
{
    const auto file = fileFor (plugin, name);

    if (file == juce::File())
        return juce::Result::fail ("Give the preset a name.");

    const auto settings = settingsOf (plugin);

    if (! hasSettings (plugin, settings))
        return juce::Result::fail (plugin.getName() + " has no settings of its own to save.");

    if (file.exists() && ! overwrite)
        return juce::Result::fail ("exists:A preset named " + file.getFileNameWithoutExtension() + " already exists.");

    if (! file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Label couldn't make the folder " + file.getParentDirectory().getFullPathName() + ".");

    // A drum kit's or a sampler's own files go with it.
    drumfiles::SavedSamples samples (samplesFor (file));
    if (playsFiles (plugin))
        if (auto result = samples.collect (settings, DrumSampler::bundleOf (plugin.edit)); result.failed())
            return result;

    juce::ValueTree preset (presetTag);
    preset.setProperty (pluginKey, kindOf (plugin), nullptr);
    preset.appendChild (settings, nullptr);

    const auto xml = preset.createXml();

    if (auto result = samples.put(); result.failed())
        return result;

    if (xml == nullptr || ! xml->writeTo (file))
        return juce::Result::fail ("Label couldn't write " + file.getFullPathName() + ".");

    samples.keep();
    return juce::Result::ok();
}

juce::Result remove (te::Plugin& plugin, const juce::String& name)
{
    const auto file = fileFor (plugin, name);

    if (file == juce::File() || ! file.existsAsFile())
        return juce::Result::fail ("There's no preset named " + name + ".");

    if (! file.deleteFile())
        return juce::Result::fail ("Label couldn't delete " + file.getFullPathName() + ".");

    samplesFor (file).deleteRecursively();

    // The last one gone: no empty folder left behind.
    if (const auto folder = file.getParentDirectory(); folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
        folder.deleteFile();

    return juce::Result::ok();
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

    auto settings = preset.getChild (0).createCopy();

    if (playsFiles (plugin))
        if (drumfiles::adopt (settings, file.getParentDirectory(), DrumSampler::bundleOf (plugin.edit)).failed())
            return {};

    return settings;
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

    // Anything the settings don't mention goes back to its default: a property that isn't
    // there reads as its default (Tracktion's cached values), for parameters and plain settings
    // alike (a synth's wave shape, chorus on/off). Only this copy's own properties stay.
    juce::Array<juce::Identifier> stale;

    for (int i = 0; i < state.getNumProperties(); ++i)
        if (const auto property = state.getPropertyName (i); ! belongsToThisCopy (property) && ! settings.hasProperty (property))
            stale.add (property);

    for (const auto& property : stale)
        state.removeProperty (property, nullptr);

    for (int i = 0; i < settings.getNumProperties(); ++i)
        if (const auto property = settings.getPropertyName (i); ! belongsToThisCopy (property))
            state.setProperty (property, settings[property], nullptr);

    // A parameter reads its attached value again only when told (as in daw/Channel). An
    // automated one follows its curve instead (and moving it would write into the curve
    // through the undo history, which can't happen while a step is being undone).
    for (auto* param : plugin.getAutomatableParameters())
        if (! automation::isAutomated (*param))
            param->updateFromAttachedValue();
}

} // namespace label::presets
