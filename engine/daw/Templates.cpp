#include "daw/Templates.h"
#include "daw/Freeze.h"
#include "daw/Sidechain.h"

#include "daw/AppFolders.h"
#include "daw/Automation.h"
#include "daw/DrumFiles.h"
#include "daw/Takes.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"

namespace label::templates
{

const std::vector<BuiltIn>& builtIns()
{
    static const std::vector<BuiltIn> list {
        { "song", "Song", "A vocal with keys, bass and a pad", { { "vocal", "" }, { "instrument", "keys" }, { "instrument", "bass" }, { "instrument", "pad" } } },
        { "vocal", "Vocal only", "One vocal track", { { "vocal", "" } } },
        { "instrumental", "Instrumental", "Keys, bass, lead and pad", { { "instrument", "keys" }, { "instrument", "bass" }, { "instrument", "lead" }, { "instrument", "pad" } } },
    };
    return list;
}

const BuiltIn* findBuiltIn (const juce::String& id)
{
    for (const auto& t : builtIns())
        if (id == t.id)
            return &t;
    return nullptr;
}

juce::File folder()
{
    return localDataFolder().getChildFile ("Templates");
}

juce::Array<juce::File> userTemplates()
{
    auto found = folder().findChildFiles (juce::File::findDirectories, false, "*." LABEL_PROJECT_EXTENSION);
    found.sort();
    return found;
}

juce::File bundleFor (const juce::String& id)
{
    if (! id.startsWith ("user:"))
        return {};

    const auto name = cleanName (id.fromFirstOccurrenceOf ("user:", false, false));
    return name.isEmpty() ? juce::File() : folder().getChildFile (name + "." LABEL_PROJECT_EXTENSION);
}

juce::String cleanName (const juce::String& name)
{
    return juce::File::createLegalFileName (name.trim()).trim().trimCharactersAtStart (".").substring (0, 80);
}

juce::Result replaceBundle (const juce::File& target, const std::function<juce::Result (const juce::File&)>& write)
{
    const auto staging = target.getParentDirectory().getChildFile (".saving");
    const auto fresh = staging.getChildFile (target.getFileName());
    const auto old = staging.getChildFile (target.getFileName() + ".old");
    const auto tidy = [&] { if (staging.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0) staging.deleteFile(); };

    // Leftovers from a save cut short (a crash): a half-written new one goes; an old one moved
    // aside but never replaced is the template itself, so it goes back first.
    fresh.deleteRecursively();
    if (old.exists() && ! target.exists() && ! old.moveFileTo (target))
        return juce::Result::fail ("An earlier copy of " + target.getFileNameWithoutExtension() + " is in " + old.getFullPathName()
                                   + " and couldn't be put back. Move it into " + target.getParentDirectory().getFullPathName() + ".");
    old.deleteRecursively();
    if (! staging.createDirectory())
        return juce::Result::fail ("Couldn't create " + staging.getFullPathName());

    if (auto result = write (fresh); result.failed())
    {
        fresh.deleteRecursively();
        tidy();
        return result;
    }

    const auto failed = [&] (const juce::String& why) {
        fresh.deleteRecursively();
        tidy();
        return juce::Result::fail (why);
    };
    const bool replacing = target.exists();
    if (replacing && ! target.moveFileTo (old))
        return failed ("Couldn't replace " + target.getFileNameWithoutExtension() + " (is a file in it open?).");
    if (! fresh.moveFileTo (target))
    {
        if (replacing && ! old.moveFileTo (target))
            return failed ("Couldn't save " + target.getFileNameWithoutExtension() + ", and the old one is now in " + old.getFullPathName() + ".");
        return failed ("Couldn't save " + target.getFileNameWithoutExtension() + ".");
    }

    old.deleteRecursively();
    tidy();
    return juce::Result::ok();
}

//==============================================================================
namespace te = tracktion::engine;

juce::File trackFolder()
{
    return folder().getChildFile ("Tracks");
}

juce::StringArray trackTemplates()
{
    juce::StringArray names;
    for (const auto& f : trackFolder().findChildFiles (juce::File::findFiles, false, "*.xml"))
        names.add (f.getFileNameWithoutExtension());
    names.sort (true);
    return names;
}

namespace
{
    juce::File trackFile (const juce::String& name)
    {
        const auto clean = cleanName (name);
        return clean.isEmpty() ? juce::File() : trackFolder().getChildFile (clean + ".xml");
    }

    /** Where a track template keeps the files of its drum kits and samplers: a folder for each. */
    juce::File samplesFor (const juce::File& file, int kit)
    {
        return file.getSiblingFile (file.getFileNameWithoutExtension() + " samples" + (kit > 0 ? " " + juce::String (kit + 1) : juce::String()));
    }

    /** The drum samplers and samplers among a track's plugins: those with files of their own. */
    juce::Array<juce::ValueTree> filePlayers (const juce::ValueTree& track)
    {
        juce::Array<juce::ValueTree> kits;
        for (const auto& child : track)
            if (const auto type = child[te::IDs::type].toString(); child.hasType (te::IDs::PLUGIN) && (type == DrumSampler::xmlTypeName || type == Sampler::xmlTypeName))
                kits.add (child);
        return kits;
    }

    /** Removes what isn't part of a track's setup: clips, take folders (their takes are this
        song's recordings), automation, sends, launcher slots. */
    void strip (juce::ValueTree tree)
    {
        for (int i = tree.getNumChildren(); --i >= 0;)
        {
            const auto child = tree.getChild (i);
            const auto isSend = child.hasType (te::IDs::PLUGIN) && child[te::IDs::type].toString() == te::AuxSendPlugin::xmlTypeName;

            if (te::Clip::isClipState (child) || takes::isFolderState (child) || child.hasType (te::IDs::AUTOMATIONCURVE)
                || child.hasType (te::IDs::CLIPSLOTS) || isSend)
                tree.removeChild (i, nullptr);
            else
                strip (child);
        }
    }
}

juce::Result saveTrack (te::AudioTrack& track, const juce::String& name, bool overwrite)
{
    const auto file = trackFile (name);
    if (file == juce::File())
        return juce::Result::fail ("Give the track template a name.");
    if (file.exists() && ! overwrite)
        return juce::Result::fail ("exists:A track template named " + file.getFileNameWithoutExtension() + " already exists.");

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

    // How the track was being played at the time, not its setup: a template saved while soloed
    // would silence the song every time it's added; one in Write mode would write over curves.
    for (const auto& id : { te::IDs::mute, te::IDs::solo, te::IDs::soloIsolate, te::IDs::automationMode })
        copy.removeProperty (id, nullptr);
    automation::forgetLanes (copy);

    strip (copy);
    sidechain::stripKeys (copy); // they name tracks of this song
    freeze::stripFrom (copy);    // its file is this song's, and the template has no clips

    // Its drum kits' and samplers' own files go with it, in place of those of the template it replaces.
    std::vector<std::unique_ptr<drumfiles::SavedSamples>> samples;
    for (const auto& state : filePlayers (copy))
    {
        samples.push_back (std::make_unique<drumfiles::SavedSamples> (samplesFor (file, (int) samples.size())));
        if (auto result = samples.back()->collect (state, DrumSampler::bundleOf (track.edit)); result.failed())
            return result;
    }
    while (samplesFor (file, (int) samples.size()).isDirectory()) // it had more kits
        samples.push_back (std::make_unique<drumfiles::SavedSamples> (samplesFor (file, (int) samples.size())));
    for (const auto& s : samples)
        if (auto result = s->put(); result.failed())
            return result;

    auto xml = copy.createXml();
    if (xml == nullptr || ! trackFolder().createDirectory() || ! xml->writeTo (file))
        return juce::Result::fail ("Couldn't write the track template.");

    for (const auto& s : samples)
        s->keep();
    return juce::Result::ok();
}

te::AudioTrack* addTrack (te::Edit& edit, const juce::String& name, juce::String& error)
{
    const auto file = trackFile (name);
    auto xml = file.existsAsFile() ? juce::parseXML (file) : nullptr;
    auto tree = xml != nullptr ? juce::ValueTree::fromXml (*xml) : juce::ValueTree();

    if (! tree.hasType (te::IDs::TRACK))
    {
        error = "That track template is missing or damaged.";
        return nullptr;
    }

    for (const auto& state : filePlayers (tree))
        if (auto result = drumfiles::adopt (state, file.getParentDirectory(), DrumSampler::bundleOf (edit)); result.failed())
        {
            error = result.getErrorMessage();
            return nullptr;
        }

    // New ids for the track and everything in it, as Tracktion's track paste gives them.
    te::EditItemID::remapIDs (tree, nullptr, edit);
    auto track = edit.insertTrack (te::TrackInsertPoint::getEndOfTracks (edit), tree, nullptr);
    auto* audio = dynamic_cast<te::AudioTrack*> (track.get());

    if (audio == nullptr)
        error = "Couldn't add the track.";
    return audio;
}

bool deleteTrack (const juce::String& name)
{
    const auto file = trackFile (name);
    if (! file.existsAsFile() || ! file.deleteFile())
        return false;

    for (int kit = 0; samplesFor (file, kit).isDirectory(); ++kit)
        samplesFor (file, kit).deleteRecursively();
    return true;
}

} // namespace label::templates
