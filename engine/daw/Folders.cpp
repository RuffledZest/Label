#include "daw/Folders.h"
#include "daw/Outputs.h"
#include "daw/Automation.h"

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
    juce::StringArray taken;
    for (auto* t : te::getAllTracks (edit))
        if (auto* f = dynamic_cast<te::FolderTrack*> (t))
            taken.add (nameOf (*f));

    for (int n = 1;; ++n)
        if (! taken.contains ("Folder " + juce::String (n)))
            return "Folder " + juce::String (n);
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
    // Straight from the plugin list: FolderTrack::getVolumePlugin() reads a pointer cached when
    // the list changes, which a just-made folder may not have caught up with.
    return folder.pluginList.findFirstPluginOfType<te::VolumeAndPanPlugin>();
}

te::VCAPlugin* vcaOf (const te::FolderTrack& folder)
{
    return folder.pluginList.findFirstPluginOfType<te::VCAPlugin>();
}

bool isVca (const te::FolderTrack& folder)
{
    return vcaOf (folder) != nullptr;
}

te::AutomatableParameter* faderOf (const te::FolderTrack& folder)
{
    if (auto* vca = vcaOf (folder))
        return vca->volParam.get();

    if (auto* vp = volumeOf (folder))
        return vp->volParam.get();

    return nullptr;
}

float volumeDbOf (const te::FolderTrack& folder)
{
    if (auto* fader = faderOf (folder))
        return te::volumeFaderPositionToDB (fader->getCurrentValue());

    return 0.0f;
}

void setVca (te::FolderTrack& folder, bool on, juce::UndoManager* um)
{
    if (isVca (folder) == on)
        return;

    auto* from = faderOf (folder);
    const auto position = from != nullptr ? automation::userValueOf (*from) : te::decibelsToVolumeFaderPosition (0.0f);
    const auto points = from != nullptr ? automation::pointsOf (*from) : juce::var (juce::Array<juce::var>());
    const auto oldKey = from != nullptr ? automation::keyOf (*from) : juce::String();
    const auto laneOpen = from != nullptr && automation::shownLanes (folder).contains (oldKey);

    // Everything but the new kind's own plugins goes: a VCA folder must hold no plugin that makes
    // Tracktion treat it as summing (FolderTrack::isSubmixFolder), and a summing folder no VCA.
    for (int i = folder.pluginList.size(); --i >= 0;)
        if (auto* p = folder.pluginList[i])
            if (on ? dynamic_cast<te::VCAPlugin*> (p) == nullptr : dynamic_cast<te::VCAPlugin*> (p) != nullptr)
                p->deleteFromParent();

    // Added to the folder's state directly: through PluginList::insertPlugin Tracktion shows a
    // "converted to submix" message when a volume plugin goes on a folder without one. Undoable.
    auto add = [&] (juce::ValueTree plugin)
    {
        te::EditItemID::readOrCreateNewID (folder.edit, plugin);
        folder.state.appendChild (plugin, um);
    };

    if (on)
        add (te::VCAPlugin::create());
    else
    {
        add (te::VolumeAndPanPlugin::create());
        add (te::LevelMeterPlugin::create());
    }

    // As Tracktion's own folders (PluginList::addDefaultTrackPlugins).
    if (folder.edit.engine.getEngineBehaviour().arePluginsRemappedWhenTempoChanges())
        if (auto* to = faderOf (folder))
            to->getPlugin()->remapOnTempoChange = true;

    if (auto* to = faderOf (folder))
    {
        automation::setPoints (*to, points, um);
        to->setParameter (position, juce::sendNotification);

        // An open volume lane stays open (the new fader has a new key). The old key stays listed
        // too: which lanes are open isn't part of undo, so undoing the switch finds it there.
        if (laneOpen)
            automation::setShown (folder, automation::keyOf (*to), true);
    }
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
    // Each in turn goes in front of the folder, so they keep their order and its place. Without a bus
    // of its own a track goes on playing into the folder's.
    const auto bus = isVca (folder) ? -1 : outputs::savedBusOf (folder);
    for (auto* t : tracksIn (folder))
    {
        if (bus >= 0 && outputs::savedBusOf (*t) < 0)
            outputs::setSavedBus (*t, bus, &edit.getUndoManager());
        edit.moveTrack (t, te::TrackInsertPoint (folder, true));
    }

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
