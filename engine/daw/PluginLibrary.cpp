#include "daw/PluginLibrary.h"
#include "daw/AppFolders.h"
#include "clap/ClapFormat.h"
#include "isolation/IsolatedPlugin.h"

namespace label
{

namespace
{
    /** The formats Label offers: VST3 and CLAP (isolation::install adds CLAP), and Audio Units on macOS. */
    std::vector<juce::AudioPluginFormat*> thirdPartyFormats (te::Engine& engine)
    {
        std::vector<juce::AudioPluginFormat*> formats;

        for (auto* format : engine.getPluginManager().pluginFormatManager.getFormats())
            if (isolation::isIsolatedFormat (format->getName()))
                formats.push_back (format);

        return formats;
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
    : juce::Thread ("Plugin scan"), engine (e)
{
}

PluginLibrary::~PluginLibrary()
{
    stopTimer();
    stopThread (15000);  // the helper scanner gives up within a slice of waiting
    *self = nullptr;
    scanner.reset();
}

juce::FileSearchPath PluginLibrary::defaultFolders()
{
    juce::FileSearchPath folders;
   #if JUCE_PLUGINHOST_VST3
    folders = juce::VST3PluginFormat().getDefaultLocationsToSearch();
   #endif
    folders.addPath (clap::ClapPluginFormat().getDefaultLocationsToSearch());
    return folders;
}

void PluginLibrary::scan (const juce::FileSearchPath& folders,
                          std::function<void (const juce::String&, float)> onProgress,
                          std::function<void (int, const std::vector<Skipped>&)> onDone,
                          bool retrySkipped)
{
    formatsToScan = thirdPartyFormats (engine);

    if (formatsToScan.empty() || isScanning())
    {
        if (onDone)
            onDone (0, {});

        return;
    }

    auto& list = engine.getPluginManager().knownPluginList;

    if (retrySkipped)
    {
        list.clearBlacklistedFiles();
        const std::scoped_lock lock (skippedLock);
        reasons.clear();
    }

    progressCallback = std::move (onProgress);
    doneCallback = std::move (onDone);
    {
        const std::scoped_lock lock (skippedLock);
        skippedThisScan.clear();
    }

    // Ours replaces Tracktion's scanner (which would start a second Label to scan in).
    std::weak_ptr<PluginLibrary*> weak = self;
    list.setCustomScanner (std::make_unique<isolation::HelperScanner> (
        [weak] (const juce::String& file, const juce::String& reason)
        {
            if (auto library = weak.lock(); library != nullptr && *library != nullptr)
            {
                const std::scoped_lock lock ((*library)->skippedLock);
                (*library)->reasons[file] = reason;
                (*library)->skippedThisScan.push_back ({ file, reason });
            }
        },
        scanTimeoutMs));
    engine.getPluginManager().abortCurrentPluginScan = [] {}; // it pointed at Tracktion's scanner

    scanning = true;
    scanFolders = folders;
    formatIndex = 0;
    inHelper = isolation::helperExecutable().existsAsFile();

    if (! inHelper)
    {
        // No helper: inside Label, a file per tick, with the dead man's pedal.
        pedal = localDataFolder().getChildFile ("plugin-scan-in-progress.txt");
        pedal.getParentDirectory().createDirectory();
    }

    scanner = makeScanner();

    if (inHelper)
        startThread();
    else
        startTimer (10);
}

std::unique_ptr<juce::PluginDirectoryScanner> PluginLibrary::makeScanner()
{
    return std::make_unique<juce::PluginDirectoryScanner> (engine.getPluginManager().knownPluginList, *formatsToScan[formatIndex],
                                                           scanFolders, true, inHelper ? juce::File() : pedal, true);
}

float PluginLibrary::progress() const
{
    return ((float) formatIndex + scanner->getProgress()) / (float) formatsToScan.size();
}

bool PluginLibrary::scanNext (juce::String& name)
{
    // One format after the other, each over every folder.
    while (! scanner->scanNextFile (true, name))
    {
        scanner.reset();  // its goodbye (KnownPluginList::scanFinished) ends the helper

        if (++formatIndex >= formatsToScan.size())
            return false;

        scanner = makeScanner();
    }

    return true;
}

void PluginLibrary::cancelScan()
{
    if (isThreadRunning())
        signalThreadShouldExit();
    else if (isTimerRunning())
        finish();
}

void PluginLibrary::run()
{
    std::weak_ptr<PluginLibrary*> weak = self;

    for (;;)
    {
        const auto next = scanner->getNextPluginFileThatWillBeScanned();
        const auto done = progress();

        juce::MessageManager::callAsync ([weak, next, done]
        {
            if (auto library = weak.lock(); library != nullptr && *library != nullptr && (*library)->progressCallback)
                (*library)->progressCallback (next, done);
        });

        juce::String name;

        if (threadShouldExit() || ! scanNext (name) || threadShouldExit())
            break;
    }

    // The scanner's goodbye (KnownPluginList::scanFinished) ends the helper, here, off the
    // message thread.
    scanner.reset();

    juce::MessageManager::callAsync ([weak]
    {
        if (auto library = weak.lock(); library != nullptr && *library != nullptr)
            (*library)->finish();
    });
}

void PluginLibrary::timerCallback()
{
    // One plugin per tick keeps the message thread free for the UI between plugins.
    juce::String name;
    const auto more = scanNext (name);

    if (progressCallback && more)
        progressCallback (name, progress());

    if (! more)
        finish();
}

void PluginLibrary::finish()
{
    stopTimer();
    scanner.reset();

    if (isThreadRunning())
        stopThread (1000);

    scanning = false;

    std::vector<Skipped> skipped;
    {
        const std::scoped_lock lock (skippedLock);
        skipped = skippedThisScan;
    }

    if (auto done = std::exchange (doneCallback, nullptr))
        done (engine.getPluginManager().knownPluginList.getNumTypes(), skipped);

    progressCallback = nullptr;
}

juce::var PluginLibrary::describeAll() const
{
    juce::Array<juce::var> list;

    // By name: a scan puts what it finds in front, so each one turned the menus' order around.
    auto types = engine.getPluginManager().knownPluginList.getTypes();
    std::stable_sort (types.begin(), types.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
    {
        const auto byName = a.name.compareNatural (b.name);
        return byName != 0 ? byName < 0 : a.fileOrIdentifier < b.fileOrIdentifier;
    });

    for (const auto& d : types)
        list.add (object ({ { "id", d.createIdentifierString() },
                            { "name", d.name },
                            { "vendor", d.manufacturerName },
                            { "instrument", d.isInstrument },
                            { "format", d.pluginFormatName } }));

    return list;
}

juce::var PluginLibrary::describeSkipped() const
{
    juce::Array<juce::var> list;
    const std::scoped_lock lock (skippedLock);

    for (const auto& file : engine.getPluginManager().knownPluginList.getBlacklistedFiles())
    {
        const auto reason = reasons.find (file);
        list.add (object ({ { "file", file },
                            { "name", juce::File::isAbsolutePath (file) ? juce::File (file).getFileNameWithoutExtension() : file },
                            { "reason", reason != reasons.end() ? reason->second : juce::String() } }));
    }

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
