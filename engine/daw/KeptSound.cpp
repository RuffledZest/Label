#include "daw/KeptSound.h"

#include "daw/Automation.h"
#include "daw/Bounce.h"
#include "daw/Freeze.h"
#include "daw/Log.h"
#include "daw/PitchEdits.h"
#include "daw/SafeWrite.h"
#include "daw/Sends.h"
#include "daw/Takes.h"
#include "daw/Vocals.h"
#include "isolation/IsolatedPlugin.h"

namespace label::keptsound
{

namespace
{
    constexpr auto indexName = "kept.json";

    /** Has the track's recordings play their pitch-corrected copies, as in the open song (an opened copy
        plays them as recorded). False if one of those isn't made yet. */
    bool playCorrected (te::AudioTrack& track, const juce::File& bundle)
    {
        for (auto* clip : track.getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && pitchedits::sync (*wave, bundle) != juce::File())
                return false;
        return true;
    }

    bool hasPitchEdits (const juce::var& track)
    {
        if (const auto* clips = track["clips"].getArray())
            for (const auto& clip : *clips)
                if (clip.hasProperty ("pitchEdits"))
                    return true;
        return false;
    }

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

bool canBeKept (te::AudioTrack& track)
{
    if (sends::isBus (track) || vocals::pluginOf (track) != nullptr || (track.getClips().isEmpty() && takes::foldersOf (track).empty()))
        return false;

    bool any = false;
    for (auto* plugin : track.pluginList)
    {
        if (plugin->getSidechainSourceID().isValid())
            return false;
        any = any || (dynamic_cast<te::ExternalPlugin*> (plugin) != nullptr && plugin->isEnabled());
    }
    return any;
}

juce::String fingerprint (const juce::var& song, const juce::var& track)
{
    const auto sound = without (track, { "name", "colour", "mute", "solo", "volumeDb", "pan", "sends", "output", "folder", "freeze", "midiControls" });
    const auto text = (juce::JSON::toString (sound, true) + "\n" + juce::JSON::toString (song["tempo"], true)
                       + (hasPitchEdits (track) ? "\ncorrected" : "")).toStdString(); // unlike the ones first kept without their corrections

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
    return Kept { file, std::max (0.0, (double) entries[index]["start"]), current, (bool) entries[index]["steady"],
                  entries[index].hasProperty ("steady") };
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

void rest (te::AudioTrack& track, const Kept& kept)
{
    track.state.setProperty (freeze::restingMark, true, nullptr);
    standIn (track, kept);
}

bool isResting (const te::AudioTrack& track)
{
    return isStandingIn (track) && (bool) track.state.getProperty (freeze::restingMark, false);
}

void wake (te::AudioTrack& track)
{
    if (isResting (track))
        freeze::unfreeze (track, nullptr);
}

bool isSilent (const Kept& kept, double from, double to)
{
    auto stream = kept.file.createInputStream();
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> reader (stream != nullptr ? wav.createReaderFor (stream.release(), true) : nullptr);
    if (reader == nullptr)
        return false;

    // Before its start and after its end there is nothing.
    const auto first = juce::jlimit ((juce::int64) 0, reader->lengthInSamples, (juce::int64) ((from - kept.start) * reader->sampleRate));
    const auto last = juce::jlimit (first, reader->lengthInSamples, (juce::int64) std::ceil ((to - kept.start) * reader->sampleRate));
    juce::AudioBuffer<float> audio ((int) reader->numChannels, (int) (last - first));
    return last == first || (reader->read (&audio, 0, audio.getNumSamples(), first, true, true)
                             && audio.getMagnitude (0, audio.getNumSamples()) < 1.0e-4f); // -80 dB
}

bool soundTheSame (const juce::File& a, const juce::File& b, const std::atomic<bool>& cancelled)
{
    juce::WavAudioFormat wav;
    const auto open = [&wav] (const juce::File& f)
    {
        auto stream = f.createInputStream();
        return std::unique_ptr<juce::AudioFormatReader> (stream != nullptr ? wav.createReaderFor (stream.release(), true) : nullptr);
    };
    const auto first = open (a), second = open (b);
    if (first == nullptr || second == nullptr || first->sampleRate != second->sampleRate
        || first->numChannels != second->numChannels || first->lengthInSamples != second->lengthInSamples)
        return false;

    constexpr int block = 32768;
    juce::AudioBuffer<float> audio ((int) first->numChannels, block);
    const auto window = (juce::int64) (first->sampleRate * 3.0);

    const auto loudness = [&] (juce::AudioFormatReader& reader, juce::int64 from, juce::int64 to)
    {
        double sum = 0;
        for (auto at = from; at < to; at += block)
        {
            const auto n = (int) std::min ((juce::int64) block, to - at);
            reader.read (&audio, 0, n, at, true, true);
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                sum += juce::square ((double) audio.getRMSLevel (ch, 0, n)) * n;
        }
        return juce::Decibels::gainToDecibels (std::sqrt (sum / (double) ((to - from) * audio.getNumChannels())), -100.0);
    };

    for (juce::int64 at = 0; at < first->lengthInSamples; at += window)
    {
        if (cancelled)
            return false;

        const auto to = std::min (at + window, first->lengthInSamples);
        const auto x = loudness (*first, at, to), y = loudness (*second, at, to);
        if (std::max (x, y) > -60.0 && std::abs (x - y) > 1.0)
            return false;
    }
    return true;
}

//==============================================================================
void Keeper::start (const juce::File& b, const juce::var& s, double rate, const std::set<int>& heavy)
{
    stop();
    bundle = b;
    song = s;
    sampleRate = juce::jlimit (44100.0, 192000.0, rate);

    const auto* tracks = song["tracks"].getArray();
    if (tracks == nullptr)
        return;

    auto entries = readIndex (bundle);

    // Half-made files from a run that was cut off.
    std::set<juce::String> named;
    for (const auto& e : entries)
        named.insert (e["file"].toString());
    for (const auto& f : folderIn (bundle).findChildFiles (juce::File::findFiles, false, "*.wav"))
        if (named.count (f.getFileName()) == 0)
            f.deleteFile();

    bool renamed = false;
    for (int place = 0; place < tracks->size(); ++place)
    {
        const auto& t = tracks->getReference (place);
        if (! isWanted (t))
            continue;

        bool upToDate = false;
        const auto i = entryFor (entries, song, t, upToDate);
        if (i < 0 || ! upToDate || ! fileOf (bundle, entries[i]).existsAsFile())
        {
            waiting.push_back ({ t, false });
            if (heavy.count (place) > 0)
                waiting.push_back ({ t, true });
            continue;
        }

        if (heavy.count (place) > 0 && ! entries[i].hasProperty ("steady"))
            waiting.push_back ({ t, true });

        if (entries[i]["name"] != t["name"])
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
    *cancelled = true;
    if (comparing.valid())
        comparing.wait(); // it stops at its next three seconds
    cancelled = std::make_shared<std::atomic<bool>> (false);
    copy.reset();
    if (rendering != juce::File())
        rendering.deleteFile();
    rendering = juce::File();
    waiting.clear();
    current = {};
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

        // Nothing to compare with: it couldn't be kept.
        if (const auto k = find (bundle, song, current.track); current.again && ! (k.has_value() && k->current))
            continue;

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
        const auto alone = aloneSong (song, current.track);
        copy = Project::open (engine, bundle, error, warnings, &alone);
        auto* track = copy != nullptr ? te::getAudioTracks (copy->getEdit())[0] : nullptr;

        // Something missing (a plugin, a sample, a corrected recording): it would be kept without it, over a good one.
        if (track == nullptr || ! warnings.isEmpty() || freeze::isFrozen (*track) || track->getClips().isEmpty() || ! playCorrected (*track, bundle))
        {
            copy.reset();
            continue;
        }

        const auto range = bounce::rangeOf (*track);
        auto folder = folderIn (bundle);
        folder.createDirectory();
        // A new name each time: Tracktion keeps a file's audio by its path.
        const auto name = juce::File::createLegalFileName (current.track["name"].toString()).trim();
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
    current = {};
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

    if (whole && current.again)
    {
        if (const auto kept = find (bundle, song, current.track); kept.has_value() && kept->current)
        {
            exporter.stop();
            copy.reset();
            // Reading two long files takes a moment: not on this thread. (Paths as text of its own:
            // a juce::File's text isn't safe to share between threads.)
            comparing = std::async (std::launch::async, [this, alive = alive, cancelled = cancelled,
                                                         a = kept->file.getFullPathName().toStdString(), b = file.getFullPathName().toStdString()]
            {
                const auto same = soundTheSame (juce::File (juce::String::fromUTF8 (a.c_str())), juce::File (juce::String::fromUTF8 (b.c_str())), *cancelled);
                juce::MessageManager::callAsync ([this, alive, same] { if (*alive) compared (same); });
            });
            return;
        }
        file.deleteFile();
    }
    else if (whole)
    {
        auto entries = readIndex (bundle);
        bool same = false;
        juce::File old;
        if (const auto i = entryFor (entries, song, current.track, same); i >= 0)
        {
            old = fileOf (bundle, entries[i]);
            entries.remove (i);
        }

        auto* entry = new juce::DynamicObject();
        entry->setProperty ("name", current.track["name"]);
        entry->setProperty ("of", fingerprint (song, current.track));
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
        logLine ("kept sound: couldn't render " + current.track["name"].toString() + (result.failed() ? ": " + result.getErrorMessage() : juce::String (": a plugin crashed")));
        file.deleteFile();
    }

    exporter.stop();
    next();
}

void Keeper::compared (bool same)
{
    rendering.deleteFile();

    auto entries = readIndex (bundle);
    bool upToDate = false;
    if (const auto i = entryFor (entries, song, current.track, upToDate); i >= 0 && upToDate)
    {
        entries[i].getDynamicObject()->setProperty ("steady", same);
        writeIndex (bundle, entries);
    }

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
