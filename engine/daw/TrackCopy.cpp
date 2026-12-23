#include "daw/TrackCopy.h"
#include "daw/Automation.h"
#include "daw/Freeze.h"
#include "daw/Sends.h"
#include "daw/Takes.h"

#include <set>

namespace label::trackcopy
{

juce::ValueTree settledStateOf (te::AudioTrack& track)
{
    // Plugins write their current settings into their state first (4OSC through the base class,
    // as ProjectFormat does: its own flush rewrites its modulation matrix every time).
    for (auto* plugin : track.pluginList)
    {
        if (dynamic_cast<te::FourOscPlugin*> (plugin) != nullptr)
            plugin->te::Plugin::flushPluginStateToValueTree();
        else
            plugin->flushPluginStateToValueTree();
    }

    auto copy = track.state.createCopy();

    // Each plugin as the user set it: playback writes an automated parameter's value under the
    // playhead into its state (a fade's end would save as silence). Volume and pan included.
    for (auto* plugin : track.pluginList)
    {
        const auto saved = copy.getChildWithProperty (te::IDs::id, plugin->itemID.toVar());
        if (saved.isValid() && saved.hasType (te::IDs::PLUGIN))
        {
            const auto index = copy.indexOf (saved);
            copy.removeChild (index, nullptr);
            copy.addChild (automation::stableStateOf (*plugin), index, nullptr);
        }
    }

    return copy;
}

juce::String nextName (const te::Edit& edit, const juce::String& name)
{
    std::set<juce::String> taken;
    for (auto* track : te::getAllTracks (edit))
        taken.insert (track->getName());

    // "Bass 2" counts on from 2; a name that is only a number, or ends in letters, starts at 2.
    auto base = name.trimEnd();
    auto number = 1;
    const auto last = base.fromLastOccurrenceOf (" ", false, false);
    if (base.containsChar (' ') && last.isNotEmpty() && last.length() < 6 && last.containsOnly ("0123456789"))
    {
        number = last.getIntValue();
        base = base.upToLastOccurrenceOf (" ", false, false).trimEnd();
    }

    juce::String next;
    do
        next = base + " " + juce::String (++number);
    while (taken.count (next) != 0);
    return next;
}

te::AudioTrack* duplicate (te::AudioTrack& track, juce::String& error)
{
    auto& edit = track.edit;

    if (sends::isBus (track))
    {
        error = "A bus can't be duplicated (each bus has its own number in the song).";
        return nullptr;
    }

    auto copy = settledStateOf (track);

    // A plugin's settled state comes without its automation curves: the copy has them too.
    for (auto* plugin : track.pluginList)
        if (auto saved = copy.getChildWithProperty (te::IDs::id, plugin->itemID.toVar()); saved.isValid())
            for (const auto& child : plugin->state)
                if (child.hasType (te::IDs::AUTOMATIONCURVE))
                    saved.appendChild (child.createCopy(), nullptr);

    freeze::stripFrom (copy); // one frozen file per track: the copy plays live
    automation::forgetLanes (copy); // the open lanes name the original's plugins
    copy.removeProperty (te::IDs::automationMode, nullptr); // it would write over the copied curves
    copy.setProperty (te::IDs::name, nextName (edit, track.getName()), nullptr);

    // A take folder names itself and its clips: stored again below under new ids.
    for (auto* clip : track.getClips())
        if (takes::folderIdOf (*clip).isNotEmpty())
            if (const auto saved = copy.getChildWithProperty (te::IDs::id, clip->itemID.toVar()); saved.isValid())
                copy.removeChild (saved, nullptr);

    for (int i = copy.getNumChildren(); --i >= 0;)
        if (takes::isFolderState (copy.getChild (i)))
            copy.removeChild (i, nullptr);

    // New ids for the track and everything in it. Ids of things outside it (the track that keys
    // its compressor) stay as they are.
    te::EditItemID::remapIDs (copy, nullptr, edit);

    // Right below the original, and in the same folder.
    auto added = edit.insertTrack (te::TrackInsertPoint (track, false), copy, nullptr);
    auto* audio = dynamic_cast<te::AudioTrack*> (added.get());

    if (audio == nullptr)
    {
        error = "Couldn't duplicate the track.";
        return nullptr;
    }

    for (auto folder : takes::foldersOf (track))
    {
        folder.id = takes::newId (edit);
        takes::store (*audio, folder, &edit.getUndoManager());
    }

    return audio;
}

} // namespace label::trackcopy
