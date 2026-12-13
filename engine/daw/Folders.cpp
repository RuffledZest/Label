#include "daw/Folders.h"

namespace label::folders
{

namespace
{
    const juce::Identifier collapsedProperty ("labelCollapsed");
    const juce::Identifier nameProperty ("labelName");
}

te::FolderTrack* create (te::Edit& edit, const juce::String& name, juce::Colour colour, te::TrackInsertPoint where)
{
    auto folder = edit.insertNewFolderTrack (where, nullptr, true); // a submix: volume and pan
    if (folder == nullptr)
        return nullptr;

    setName (*folder, name, &edit.getUndoManager());
    folder->setColour (colour);
    return folder.get();
}

juce::String nameOf (const te::FolderTrack& folder)
{
    if (const auto name = folder.state[nameProperty].toString(); name.isNotEmpty())
        return name;

    return folder.getName();
}

void setName (te::FolderTrack& folder, const juce::String& name, juce::UndoManager* um)
{
    folder.state.setProperty (nameProperty, name.trim().substring (0, 100), um);
}

juce::String nextName (const te::Edit& edit)
{
    int count = 0;
    for (auto* t : te::getAllTracks (edit))
        if (dynamic_cast<te::FolderTrack*> (t) != nullptr)
            ++count;

    return "Folder " + juce::String (count + 1);
}

te::FolderTrack* folderOf (const te::Track& track)
{
    return dynamic_cast<te::FolderTrack*> (track.getParentTrack());
}

juce::Array<te::Track*> tracksIn (const te::FolderTrack& folder)
{
    return folder.getAllSubTracks (false);
}

te::VolumeAndPanPlugin* volumeOf (const te::FolderTrack& folder)
{
    // Not FolderTrack::getVolumePlugin(): that is updated asynchronously after the plugin is added.
    return folder.pluginList.findFirstPluginOfType<te::VolumeAndPanPlugin>();
}

bool isCollapsed (const te::FolderTrack& folder)
{
    return (bool) folder.state.getProperty (collapsedProperty, false);
}

void setCollapsed (te::FolderTrack& folder, bool collapsed)
{
    if (collapsed)
        folder.state.setProperty (collapsedProperty, true, nullptr);
    else
        folder.state.removeProperty (collapsedProperty, nullptr);
}

void unpack (te::Edit& edit, te::FolderTrack& folder)
{
    // Each in turn goes in front of the folder, so they keep their order and its place.
    for (auto* t : tracksIn (folder))
        edit.moveTrack (t, te::TrackInsertPoint (folder, true));

    edit.deleteTrack (&folder);
}

juce::Array<te::Track*> tracksInOrder (const te::Edit& edit)
{
    juce::Array<te::Track*> out;
    for (auto* t : te::getAllTracks (edit)) // depth first: a folder, then what's in it
        if (dynamic_cast<te::AudioTrack*> (t) != nullptr || dynamic_cast<te::FolderTrack*> (t) != nullptr)
            out.add (t);
    return out;
}

} // namespace label::folders
