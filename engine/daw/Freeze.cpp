#include "daw/Freeze.h"

#include "daw/Sends.h"

namespace label::freeze
{

namespace
{
    // Read by Tracktion (patches/tracktion_engine/0005): the file a track plays in place of its
    // clips and where in the song it starts (and pluginMark, on the plugins frozen into it).
    const juce::Identifier fileId ("appFreezeFile"), startId ("appFreezeStart");
}

juce::String problemWith (te::AudioTrack& track)
{
    if (sends::isBus (track))
        return "A bus has no clips of its own: freeze the tracks that feed it.";

    if (isFrozen (track))
        return track.getName() + " is frozen already.";

    if (track.getClips().isEmpty())
        return "That track has no clips to freeze.";

    return {};
}

bool isFrozen (const te::AudioTrack& track)
{
    return track.state.getProperty (fileId).toString().isNotEmpty();
}

juce::File fileOf (const te::AudioTrack& track)
{
    const auto path = track.state.getProperty (fileId).toString();
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

double startOf (const te::AudioTrack& track)
{
    return (double) track.state.getProperty (startId, 0.0);
}

juce::Array<te::Plugin*> pluginsCovered (te::AudioTrack& track)
{
    juce::Array<te::Plugin*> covered;

    for (auto* plugin : track.pluginList)
    {
        if (dynamic_cast<te::VolumeAndPanPlugin*> (plugin) != nullptr)
            break;

        if (dynamic_cast<te::AuxSendPlugin*> (plugin) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (plugin) == nullptr
            && dynamic_cast<te::AuxReturnPlugin*> (plugin) == nullptr)
            covered.add (plugin);
    }

    return covered;
}

bool isFrozen (const te::Plugin& plugin)
{
    return (bool) plugin.state.getProperty (pluginMark, false);
}

void freeze (te::AudioTrack& track, const juce::File& file, double startSeconds, juce::UndoManager* um)
{
    for (auto* plugin : pluginsCovered (track))
        plugin->state.setProperty (pluginMark, true, um);

    // The file last: setting it rebuilds playback (0005), by then with the plugins marked.
    track.state.setProperty (startId, startSeconds, um);
    track.state.setProperty (fileId, file.getFullPathName(), um);
}

void unfreeze (te::AudioTrack& track, juce::UndoManager* um)
{
    for (auto* plugin : track.pluginList)
        if (isFrozen (*plugin))
            plugin->state.removeProperty (pluginMark, um);

    track.state.removeProperty (startId, um);
    track.state.removeProperty (fileId, um);
    track.state.removeProperty (standInMark, um);
    track.state.removeProperty (restingMark, um);
}

juce::String lockedMessage (const te::AudioTrack& track)
{
    if ((bool) track.state.getProperty (standInMark, false))
        return track.getName() + " plays its kept sound, as a plugin is missing: unfreeze it to change its clips or effects.";

    return track.getName() + " is frozen: unfreeze it to change its clips or effects.";
}

juce::File folderIn (const juce::File& bundle)
{
    return bundle.getChildFile ("freeze");
}

void relocate (te::Edit& edit, const juce::File& oldBundle, const juce::File& newBundle)
{
    for (auto* track : te::getAudioTracks (edit))
        if (const auto file = fileOf (*track); file.isAChildOf (oldBundle))
            track->state.setProperty (fileId, newBundle.getChildFile (file.getRelativePathFrom (oldBundle)).getFullPathName(), nullptr);
}

void adopt (te::Edit& edit, const juce::File& bundle)
{
    for (auto* track : te::getAudioTracks (edit))
    {
        const auto file = fileOf (*track);

        if (! isFrozen (*track) || file.isAChildOf (bundle))
            continue;

        // (kept/ for a track playing its kept sound, freeze/ for a frozen one.)
        if (const auto copy = bundle.getChildFile (file.getParentDirectory().getFileName()).getChildFile (file.getFileName()); copy.existsAsFile())
            track->state.setProperty (fileId, copy.getFullPathName(), nullptr);
    }
}

void stripFrom (juce::ValueTree state)
{
    state.removeProperty (fileId, nullptr);
    state.removeProperty (startId, nullptr);
    state.removeProperty (standInMark, nullptr);
    state.removeProperty (restingMark, nullptr);

    for (auto child : state)
        if (child.hasType (te::IDs::PLUGIN))
            child.removeProperty (pluginMark, nullptr);
}

void removeUnused (te::Edit& edit, const juce::File& folder)
{
    std::set<juce::File> used;

    for (auto* track : te::getAudioTracks (edit))
        if (isFrozen (*track))
            used.insert (fileOf (*track));

    for (const auto& file : folder.findChildFiles (juce::File::findFiles, false))
        if (used.count (file) == 0)
            file.deleteFile();
}

} // namespace label::freeze
