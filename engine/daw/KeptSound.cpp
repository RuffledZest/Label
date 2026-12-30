#include "daw/KeptSound.h"

#include "daw/Automation.h"
#include "daw/Bounce.h"
#include "daw/Freeze.h"
#include "daw/Log.h"
#include "daw/SafeWrite.h"
#include "isolation/IsolatedPlugin.h"

#include <set>

namespace label::keptsound
{

namespace
{
    constexpr auto indexName = "kept.json";

    /** A copy of an object without some of its properties. */
    juce::var without (const juce::var& object, std::initializer_list<const char*> names)
    {
        auto* o = object.getDynamicObject();
        if (o == nullptr)
            return object;

        auto* result = new juce::DynamicObject();
        for (const auto& p : o->getProperties())
            if (std::none_of (names.begin(), names.end(), [&] (const char* n) { return p.name == juce::Identifier (n); }))
                result->setProperty (p.name, p.value);
        return juce::var (result);
    }

    bool isThirdParty (const juce::var& plugin)
    {
        return plugin["type"].toString() == te::ExternalPlugin::xmlTypeName;
    }

    juce::Array<juce::var> readIndex (const juce::File& bundle)
    {
        const auto index = juce::JSON::parse (folderIn (bundle).getChildFile (indexName));
        const auto* tracks = index["tracks"].getArray();
        return tracks != nullptr ? *tracks : juce::Array<juce::var>();
    }

    /** The file an entry names, if it is a plain name in kept/ (the index may come from elsewhere). */
    juce::File fileOf (const juce::File& bundle, const juce::var& entry)
    {
        const auto name = entry["file"].toString();
        if (name.isEmpty() || name != juce::File::createLegalFileName (name))
            return {};
        return folderIn (bundle).getChildFile (name);
    }

    bool writeIndex (const juce::File& bundle, const juce::Array<juce::var>& entries)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("tracks", entries);
        return safewrite::text (folderIn (bundle).getChildFile (indexName), juce::JSON::toString (juce::var (o)));
    }

    int tracksNamed (const juce::var& song, const juce::String& name)
    {
        int count = 0;
        if (const auto* tracks = song["tracks"].getArray())
            for (const auto& t : *tracks)
                count += t["name"].toString() == name ? 1 : 0;
        return count;
    }

    /** The entry for a track: the one for just this sound, or else (its name being the song's only
        one) the last one kept under its name. */
    int entryFor (const juce::Array<juce::var>& entries, const juce::var& song, const juce::var& track, bool& current)
    {
        const auto of = fingerprint (song, track);
        current = true;
        for (int i = 0; i < entries.size(); ++i)
            if (entries[i]["of"].toString() == of)
                return i;

        current = false;
        const auto name = track["name"].toString();
        if (tracksNamed (song, name) == 1)
            for (int i = 0; i < entries.size(); ++i)
                if (entries[i]["name"].toString() == name)
                    return i;
        return -1;
    }
}

juce::File folderIn (const juce::File& bundle)    { return bundle.getChildFile ("kept"); }

bool isWanted (const juce::var& track)
{
    const auto kind = track["kind"].toString();
    if ((kind != "audio" && kind != "instrument") || track["freeze"].isObject())
        return false;
    if (track["clips"].size() == 0 && track["takeFolders"].size() == 0)
        return false;

    bool any = false;
    if (const auto* plugins = track["plugins"].getArray())
        for (const auto& p : *plugins)
        {
            if (p.hasProperty ("key"))
                return false;
            any = any || (isThirdParty (p) && (! p.hasProperty ("enabled") || (bool) p["enabled"]));
        }
    return any;
}

juce::String fingerprint (const juce::var& song, const juce::var& track)
{
    const auto sound = without (track, { "name", "colour", "mute", "solo", "volumeDb", "pan", "sends", "output", "folder", "freeze", "midiControls" });
    const auto text = (juce::JSON::toString (sound, true) + "\n" + juce::JSON::toString (song["tempo"], true)).toStdString();

    // FNV-1a, with the length: it only has to tell a changed track from an unchanged one.
    juce::uint64 hash = 14695981039346656037ull;
    for (const auto c : text)
        hash = (hash ^ (juce::uint8) c) * 1099511628211ull;
    return juce::String::toHexString ((juce::int64) hash) + "-" + juce::String ((juce::int64) text.size());
}

juce::var aloneSong (const juce::var& song, const juce::var& track)
{
    auto alone = without (song, { "tracks", "master", "markers", "notes", "playback" });
    auto only = without (track, { "sends", "output", "folder", "midiControls" });
    only.getDynamicObject()->setProperty ("mute", false);
    only.getDynamicObject()->setProperty ("solo", false);
    alone.getDynamicObject()->setProperty ("tracks", juce::Array<juce::var> { only });
    return alone;
}

std::optional<Kept> find (const juce::File& bundle, const juce::var& song, const juce::var& track)
{
    if (! isWanted (track))
        return {};

    const auto entries = readIndex (bundle);
    bool current = false;
    const auto index = entryFor (entries, song, track, current);
    if (index < 0)
        return {};

    const auto file = fileOf (bundle, entries[index]);
    if (! file.existsAsFile())
        return {};
    return Kept { file, std::max (0.0, (double) entries[index]["start"]), current };
}

void standIn (te::AudioTrack& track, const Kept& kept)
{
    track.state.setProperty (freeze::standInMark, true, nullptr);
    freeze::freeze (track, kept.file, kept.start, nullptr);
}

bool isStandingIn (const te::AudioTrack& track)
{
    return freeze::isFrozen (track) && (bool) track.state.getProperty (freeze::standInMark, false);
}

//==============================================================================
void Keeper::start (const juce::File& b, const juce::var& s, double rate)
{
    stop();
    bundle = b;
    song = s;
    sampleRate = juce::jlimit (44100.0, 192000.0, rate);

    const auto* tracks = song["tracks"].getArray();
    if (tracks == nullptr)
        return;

    auto entries = readIndex (bundle);
    bool renamed = false;
    for (const auto& t : *tracks)
    {
        if (! isWanted (t))
            continue;

        bool upToDate = false;
        const auto i = entryFor (entries, song, t, upToDate);
        if (i < 0 || ! upToDate || ! fileOf (bundle, entries[i]).existsAsFile())
        {
            waiting.push_back (t);
        }
        else if (entries[i]["name"] != t["name"])
        {
            entries[i].getDynamicObject()->setProperty ("name", t["name"]); // found by it once the track changes
            renamed = true;
        }
    }
    if (renamed)
        writeIndex (bundle, entries);

    busy = ! waiting.empty();
    if (busy)
        next();
    else
        tidy();
}

void Keeper::tidy()
{
    const auto entries = readIndex (bundle);
    std::set<int> used;

    if (const auto* tracks = song["tracks"].getArray())
        for (const auto& t : *tracks)
            if (isWanted (t))
            {
                bool upToDate = false;
                const auto i = entryFor (entries, song, t, upToDate);
                if (i < 0 || ! upToDate || ! fileOf (bundle, entries[i]).existsAsFile())
                    return; // one couldn't be made (its plugin is missing): an older one may be all there is
                used.insert (i);
            }

    juce::Array<juce::var> left;
    for (int i = 0; i < entries.size(); ++i)
        if (used.count (i) > 0)
            left.add (entries[i]);

    if (left.size() == entries.size() || ! writeIndex (bundle, left))
        return;
    for (int i = 0; i < entries.size(); ++i)
        if (used.count (i) == 0)
            fileOf (bundle, entries[i]).deleteFile();
}

void Keeper::stop()
{
    *alive = false;
    alive = std::make_shared<bool> (true);
    exporter.stop();
    copy.reset();
    if (rendering != juce::File())
        rendering.deleteFile();
    rendering = juce::File();
    waiting.clear();
    current = juce::var();
    busy = false;
}

void Keeper::next()
{
    copy.reset();
    rendering = juce::File();

    while (! waiting.empty())
    {
        current = waiting.front();
        waiting.erase (waiting.begin());

        juce::int64 kept = 0;
        for (const auto& f : folderIn (bundle).findChildFiles (juce::File::findFiles, false))
            kept += f.getSize();
        if (kept >= mostBytes || safewrite::bytesFree (bundle).value_or (roomToLeave) < roomToLeave)
        {
            logLine ("kept sound: no more room for this song's");
            break;
        }

        juce::String error;
        juce::StringArray warnings;
        const auto alone = aloneSong (song, current);
        copy = Project::open (engine, bundle, error, warnings, &alone);
        auto* track = copy != nullptr ? te::getAudioTracks (copy->getEdit())[0] : nullptr;

        // Something missing (a plugin, a sample): it would be kept without it, over a good one.
        if (track == nullptr || ! warnings.isEmpty() || freeze::isFrozen (*track) || track->getClips().isEmpty())
        {
            copy.reset();
            continue;
        }

        const auto range = bounce::rangeOf (*track);
        auto folder = folderIn (bundle);
        folder.createDirectory();
        // A new name each time: Tracktion keeps a file's audio by its path.
        const auto name = juce::File::createLegalFileName (current["name"].toString()).trim();
        rendering = folder.getNonexistentChildFile (name.isNotEmpty() ? name : "Track", ".wav", false);
        startSeconds = range.getStart();

        Exporter::Settings settings;
        settings.bitDepth = 32;
        settings.tailSeconds = 0.0;
        settings.sampleRate = sampleRate;
        settings.range = range;
        settings.track = track->itemID;
        exporter.start (copy->getEdit(), settings, rendering, [] (float) {}, [this, alive = alive] (juce::Result result, juce::File file)
        {
            // Off the exporter's own call: finishing lets go of the song it rendered.
            juce::MessageManager::callAsync ([this, alive, result, file]
            {
                if (*alive)
                    finished (result, file);
            });
        });
        return;
    }

    waiting.clear();
    current = juce::var();
    busy = false;
    tidy();
}

void Keeper::finished (juce::Result result, const juce::File& file)
{
    // A plugin that crashed on the way was silent from there.
    bool whole = result.wasOk() && file.existsAsFile();
    if (copy != nullptr)
        for (auto* track : te::getAudioTracks (copy->getEdit()))
            for (auto* plugin : track->pluginList)
                if (auto* isolated = automation::isolatedOf (*plugin); isolated != nullptr && isolated->hasCrashed())
                    whole = false;

    if (whole)
    {
        auto entries = readIndex (bundle);
        bool same = false;
        juce::File old;
        if (const auto i = entryFor (entries, song, current, same); i >= 0)
        {
            old = fileOf (bundle, entries[i]);
            entries.remove (i);
        }

        auto* entry = new juce::DynamicObject();
        entry->setProperty ("name", current["name"]);
        entry->setProperty ("of", fingerprint (song, current));
        entry->setProperty ("file", file.getFileName());
        entry->setProperty ("start", startSeconds);
        entries.add (juce::var (entry));

        // The old one goes only once the new one is named.
        if (writeIndex (bundle, entries))
        {
            if (old != juce::File() && old != file)
                old.deleteFile();
        }
        else
        {
            file.deleteFile();
        }
    }
    else
    {
        logLine ("kept sound: couldn't render " + current["name"].toString() + (result.failed() ? ": " + result.getErrorMessage() : juce::String (": a plugin crashed")));
        file.deleteFile();
    }

    exporter.stop();
    next();
}

bool Keeper::owns (te::Plugin& plugin) const
{
    return copy != nullptr && &plugin.edit == &copy->getEdit();
}

bool Keeper::owns (const juce::AudioPluginInstance& instance) const
{
    if (copy != nullptr)
        for (auto* track : te::getAudioTracks (copy->getEdit()))
            for (auto* plugin : track->pluginList)
                if (automation::isolatedOf (*plugin) == &instance)
                    return true;
    return false;
}

} // namespace label::keptsound
