#include "daw/PluginLibrary.h"
#include "daw/AppFolders.h"

namespace label
{

namespace
{
    juce::AudioPluginFormat* vst3Format (te::Engine& engine)
    {
        for (auto* format : engine.getPluginManager().pluginFormatManager.getFormats())
            if (format->getName() == "VST3")
                return format;

        return nullptr;
    }

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [key, value] : fields)
            o->setProperty (key, value);
        return juce::var (o);
    }
}

PluginLibrary::PluginLibrary (te::Engine& e)
    : engine (e)
{
}

PluginLibrary::~PluginLibrary()
{
    stopTimer();
}

juce::FileSearchPath PluginLibrary::defaultFolders()
{
   #if JUCE_PLUGINHOST_VST3
    return juce::VST3PluginFormat().getDefaultLocationsToSearch();
   #else
    return {};
   #endif
}

void PluginLibrary::scan (const juce::FileSearchPath& folders,
                          std::function<void (const juce::String&, float)> onProgress,
                          std::function<void (int)> onDone)
{
    auto* format = vst3Format (engine);

    if (format == nullptr || isScanning())
    {
        if (onDone)
            onDone (0);

        return;
    }

    progressCallback = std::move (onProgress);
    doneCallback = std::move (onDone);

    const auto pedal = localDataFolder().getChildFile ("plugin-scan-in-progress.txt");
    pedal.getParentDirectory().createDirectory();

    scanner = std::make_unique<juce::PluginDirectoryScanner> (engine.getPluginManager().knownPluginList, *format,
                                                              folders, true, pedal, true);
    startTimer (10);
}

void PluginLibrary::timerCallback()
{
    // One plugin per tick keeps the message thread free for the UI between plugins.
    juce::String name;
    const auto more = scanner->scanNextFile (true, name);

    if (progressCallback)
        progressCallback (name, scanner->getProgress());

    if (more)
        return;

    stopTimer();
    scanner.reset();

    if (doneCallback)
        doneCallback (engine.getPluginManager().knownPluginList.getNumTypes());
}

juce::var PluginLibrary::describeAll() const
{
    juce::Array<juce::var> list;

    for (const auto& d : engine.getPluginManager().knownPluginList.getTypes())
        list.add (object ({ { "id", d.createIdentifierString() },
                            { "name", d.name },
                            { "vendor", d.manufacturerName },
                            { "instrument", d.isInstrument },
                            { "format", d.pluginFormatName } }));

    return list;
}

std::optional<juce::PluginDescription> PluginLibrary::find (const juce::String& id) const
{
    for (const auto& d : engine.getPluginManager().knownPluginList.getTypes())
        if (d.createIdentifierString() == id)
            return d;

    return std::nullopt;
}

te::Plugin::Ptr PluginLibrary::create (te::Edit& edit, const juce::String& id, juce::String& error) const
{
    const auto description = find (id);

    if (! description.has_value())
    {
        error = "That plugin isn't in the plugin list. Scan for plugins first.";
        return {};
    }

    auto plugin = edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, *description);
    auto* external = dynamic_cast<te::ExternalPlugin*> (plugin.get());

    if (external == nullptr || external->getAudioPluginInstance() == nullptr)
    {
        error = description->name + " couldn't be loaded.";
        return {};
    }

    return plugin;
}

} // namespace label
