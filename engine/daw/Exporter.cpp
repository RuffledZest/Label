#include "daw/Exporter.h"

#include "daw/FlacTags.h"
#include "daw/Folders.h"
#include "daw/Markers.h"
#include "daw/Outputs.h"
#include "daw/Sends.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"

namespace label
{

namespace
{
    /** What each of these files does to all of them together. */
    std::optional<causes::Report> causesAmong (te::Engine& engine, const std::vector<Exporter::Written>& files, const std::function<bool()>& shouldStop)
    {
        std::vector<std::shared_ptr<juce::AudioFormatReader>> readers;
        std::vector<causes::Source> sources;
        juce::int64 length = 0;

        for (const auto& f : files)
        {
            const std::shared_ptr<juce::AudioFormatReader> reader (te::AudioFileUtils::createReaderFor (engine, f.file));
            if (reader == nullptr)
                return {};
            readers.push_back (reader);
            length = std::max (length, reader->lengthInSamples);
            sources.push_back ([reader] (juce::AudioBuffer<float>& out, juce::int64 start)
            {
                if (const auto count = (int) std::min ((juce::int64) out.getNumSamples(), reader->lengthInSamples - start); count > 0)
                    reader->read (&out, 0, count, start, true, true);
            });
        }

        if (readers.empty())
            return {};
        return causes::find (sources, length, readers.front()->sampleRate, shouldStop);
    }
}

namespace
{
    /** When the last drum hit or sampler note has rung out, in seconds. */
    double hitsRingUntil (te::Edit& edit)
    {
        double until = 0;

        for (auto* track : te::getAudioTracks (edit))
            for (auto* plugin : track->pluginList)
            {
                auto* drums = dynamic_cast<DrumSampler*> (plugin);
                auto* sampler = dynamic_cast<Sampler*> (plugin);
                if (plugin->isEnabled() && (drums != nullptr || sampler != nullptr))
                    for (auto* clip : track->getClips())
                        if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                            for (auto* note : midi->getSequenceLooped().getNotes())
                            {
                                const auto at = note->getEditStartTime (*midi);
                                const auto held = (juce::jmin (note->getEditEndTime (*midi), midi->getEditTimeRange().getEnd()) - at).inSeconds();
                                if (midi->getEditTimeRange().contains (at))
                                    until = juce::jmax (until, at.inSeconds() + (drums != nullptr ? drums->ringSeconds (note->getNoteNumber()) : sampler->ringSeconds (note->getNoteNumber(), held)));
                            }
            }

        return until;
    }

    /** Where an export of the whole song ends: at the end marker exactly, or after the last clip with
        its tail (reverbs, note releases, and the last drum hits, which may outlast the usual tail). */
    double songEnd (te::Edit& edit, const Exporter::Settings& s)
    {
        if (s.endSeconds.has_value())
            return *s.endSeconds;

        const auto length = edit.getLength().inSeconds();
        return length + (s.tailSeconds > 0 ? juce::jmax (s.tailSeconds, hitsRingUntil (edit) - length) : 0.0);
    }

    constexpr double shortestPart = 0.05;

    /** A file's tags, named as its format's writer wants them (a FLAC file's: FlacTags.h).
        part: the section's or track's name; number: which section it is (0: none). */
    juce::StringPairArray tagsFor (const Exporter::Settings& s, const juce::String& part = {}, int number = 0)
    {
        const auto title = s.tags.title.isEmpty() || part.isEmpty() ? s.tags.title : s.tags.title + " - " + part;
        const auto flac = s.format == "flac";
        juce::StringPairArray tags;
        const auto add = [&] (const char* inFlac, const char* id3, const juce::String& value)
        {
            if (value.isNotEmpty())
                tags.set (flac ? inFlac : id3, value);
        };

        add ("TITLE", "id3title", title);
        add ("ARTIST", "id3artist", s.tags.artist);
        add ("ALBUM", "id3album", s.tags.album);
        if (tags.size() > 0 && number > 0)
            add ("TRACKNUMBER", "id3trackNumber", juce::String (number));
        return tags;
    }

    /** Tracks a stem render may mute (the ones the user left unmuted), for sendsWhileMuted.
        Read while render graphs are built, which can be off the message thread. */
    std::mutex stemMutesLock;
    std::set<te::EditItemID> tracksMutedForStems;

    void setTracksMutedForStems (std::set<te::EditItemID> tracks)
    {
        const std::scoped_lock lock (stemMutesLock);
        tracksMutedForStems = std::move (tracks);
    }

    /** Writes one part of a rendered mix as a file of its own, in the export's format: turned to the
        loudness target by its own loudness, and dithered, as Tracktion does for a whole song. */
    bool cutPart (te::Engine& engine, juce::AudioFormatReader& mix, juce::Range<double> range, const juce::File& file,
                  const juce::StringPairArray& tags, const Exporter::Settings& s, const te::RenderSpecification& spec,
                  const std::atomic<bool>& abort)
    {
        const auto sampleAt = [&] (double seconds) { return std::clamp ((juce::int64) std::llround (seconds * mix.sampleRate), (juce::int64) 0, (juce::int64) mix.lengthInSamples); };
        const auto start = sampleAt (range.getStart()), end = sampleAt (range.getEnd());
        const auto channels = s.mono ? 1 : (int) mix.numChannels;
        constexpr int blockSize = 16384;
        juce::AudioBuffer<float> whole ((int) mix.numChannels, blockSize);
        juce::AudioBuffer<float> buffer (whole.getArrayOfWritePointers(), channels, blockSize); // its first channels

        const auto eachBlock = [&] (auto&& use)
        {
            for (auto pos = start; pos < end; pos += blockSize)
            {
                const auto count = (int) std::min ((juce::int64) blockSize, end - pos);
                if (abort || ! mix.read (&whole, 0, count, pos, true, true))
                    return false;

                // Mono is the mean of both sides: a sound in the middle keeps its level.
                if (s.mono && whole.getNumChannels() > 1)
                {
                    whole.addFrom (0, 0, whole, 1, 0, count);
                    whole.applyGain (0, 0, count, 0.5f);
                }

                if (! use (count))
                    return false;
            }
            return true;
        };

        auto gain = 1.0f;
        if (s.loudnessTarget.has_value())
        {
            te::LoudnessMeter meter;
            meter.prepare (mix.sampleRate, channels, blockSize);
            if (! eachBlock ([&] (int count) { meter.process (buffer.getArrayOfReadPointers(), channels, count); return true; }))
                return false;

            meter.flush();
            if (const auto r = meter.getReadings(); r.integratedValid) // silent, or too short to measure: left as it is
                gain = juce::Decibels::decibelsToGain (juce::jmin ((float) *s.loudnessTarget - r.integratedLufs,
                                                                   (float) s.truePeakCeilingDb - r.truePeakDb));
        }

        auto& formats = engine.getAudioFileFormatManager();
        auto* format = s.format == "mp3" ? formats.getLameFormat() : s.format == "flac" ? formats.getFlacFormat() : formats.getWavFormat();
        if (format == nullptr)
            return false;

        te::AudioFileWriter writer (te::AudioFile (engine, file), format, channels, mix.sampleRate, spec.bitDepth,
                                    s.format == "flac" ? juce::StringPairArray() : te::translateMetadataForFormat (tags, spec.format), spec.quality);
        if (! writer.isOpen())
            return false;

        std::vector<te::Ditherer> ditherers ((size_t) channels);
        for (auto& d : ditherers)
            d.reset (spec.bitDepth);

        return eachBlock ([&] (int count)
        {
            buffer.applyGain (0, count, gain);
            if (spec.dither)
                for (int c = 0; c < channels; ++c)
                    ditherers[(size_t) c].process (buffer.getWritePointer (c), count);
            return writer.appendBuffer (buffer, count);
        });
    }

    /** Loudness results from te::analyseAudioFile: under "levels" (or at the top level). */
    juce::var levelsOf (const juce::var& analysis)
    {
        return analysis["levels"].isObject() ? analysis["levels"] : analysis;
    }
}

Exporter::~Exporter()
{
    stop();
}

void Exporter::stop()
{
    *alive = false; // what the message loop still has in hand for this export does nothing
    alive = std::make_shared<bool> (true);
    stopTimer();
    abortAnalysis = true;

    if (analysis.joinable())
        analysis.join();

    queue.reset(); // cancels and joins a render in progress, and restores muted tracks
    setTracksMutedForStems ({});
    restoreBypassed();
    mutesBefore.clear();
    cuts.clear();
    analysing = false;
    progressCallback = nullptr;
    doneCallback = nullptr;
    edit = nullptr;
}

void Exporter::restoreBypassed()
{
    // Straight on the state, outside undo: the bypass was never the user's change.
    for (auto& p : bypassed)
        p->state.setProperty (te::IDs::enabled, true, nullptr);

    bypassed.clear();
}

juce::String Exporter::validate (const Settings& s)
{
    if (s.format != "wav" && s.format != "flac" && s.format != "mp3")
        return "Choose WAV, FLAC or MP3.";

    if (s.format == "mp3")
    {
        if (! canWriteMp3())
            return "MP3 isn't available: the MP3 encoder (libmp3lame) is missing from Label's folder.";

        if (std::find (mp3BitRates().begin(), mp3BitRates().end(), s.mp3Kbps) == mp3BitRates().end())
            return "MP3 bit rate must be 128, 160, 192, 224, 256 or 320 kb/s.";

        // MP3 tops out at 48 kHz.
        if (s.sampleRate != 44100.0 && s.sampleRate != 48000.0)
            return "MP3 supports 44.1 or 48 kHz.";
    }
    else
    {
        if (s.bitDepth != 16 && s.bitDepth != 24 && s.bitDepth != 32)
            return "Bit depth must be 16, 24 or 32.";

        if (s.format == "flac" && s.bitDepth == 32)
            return "FLAC supports 16 or 24-bit.";
    }

    if (s.sampleRate < 22050.0 || s.sampleRate > 192000.0)
        return "Sample rate must be between 22.05 and 192 kHz.";

    if (s.range.has_value() && s.range->getLength() < shortestPart)
        return "The range is too short to export.";

    if (s.loudnessTarget.has_value() && (*s.loudnessTarget < -40.0 || *s.loudnessTarget > -5.0))
        return "Choose a loudness between -40 and -5 LUFS.";

    if (s.truePeakCeilingDb > 0.0 || s.truePeakCeilingDb < -12.0)
        return "Choose a peak ceiling between -12 and 0 dBTP.";

    return {};
}

bool Exporter::canWriteMp3()
{
    return te::LAMEManager::lameIsAvailable();
}

const std::vector<int>& Exporter::mp3BitRates()
{
    static const std::vector<int> rates { 128, 160, 192, 224, 256, 320 };
    return rates;
}

juce::Array<te::AudioTrack*> Exporter::stemTracks (te::Edit& edit)
{
    juce::Array<te::AudioTrack*> tracks;
    std::set<int> fedBuses;

    // Muted by the user, or in a folder or into a bus the user muted (silent in the mix either way).
    const auto muted = [] (te::AudioTrack& t)
    {
        auto* folder = folders::folderOf (t);
        const auto buses = outputs::busesAfter (t);
        return t.isMuted (false) || std::any_of (buses.begin(), buses.end(), [] (te::AudioTrack* bus) { return bus->isMuted (false); }) || (folder != nullptr && folder->isMuted (false));
    };

    for (auto* t : te::getAudioTracks (edit))
        if (! muted (*t))
            for (auto* send : sends::sendsOf (*t))
                if (auto* bus = sends::findBus (edit, send->getBusNumber()); bus != nullptr && ! (outputs::busesAfter (*t).contains (bus)))
                    fedBuses.insert (send->getBusNumber()); // (one it plays into: the send is in its own stem)

    for (auto* t : te::getAudioTracks (edit))
    {
        if (muted (*t))
            continue;

        if (sends::isBus (*t) ? fedBuses.count (sends::busNumberOf (*t)) > 0 : ! t->getClips().isEmpty())
            tracks.add (t);
    }

    return tracks;
}

std::vector<Exporter::Settings::Part> Exporter::sectionsOf (te::Edit& edit, const Settings& s)
{
    std::vector<Settings::Part> parts;
    const auto marks = markers::listOf (edit);
    if (marks.empty())
        return parts;

    const auto timeOf = [&] (double beat) { return edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds(); };
    const auto end = songEnd (edit, s);
    const auto add = [&] (const juce::String& name, double from, double to)
    {
        if (juce::jmin (to, end) - from >= shortestPart)
            parts.push_back ({ name, { from, juce::jmin (to, end) } });
    };

    const auto first = timeOf (marks.front().beat);
    for (auto* track : te::getAudioTracks (edit))
        if (parts.empty() && std::any_of (track->getClips().begin(), track->getClips().end(),
                                          [&] (te::Clip* c) { return c->getPosition().getStart().inSeconds() < first - shortestPart; }))
            add ("Start", 0.0, first);

    for (size_t i = 0; i < marks.size(); ++i)
        add (marks[i].name, timeOf (marks[i].beat), i + 1 < marks.size() ? timeOf (marks[i + 1].beat) : end);

    return parts;
}

bool Exporter::sendsWhileMuted (te::AuxSendPlugin& send)
{
    auto* track = dynamic_cast<te::AudioTrack*> (send.getOwnerTrack());
    if (track == nullptr)
        return false;

    // One that another track's solo silences stays out of the bus's stem too, as in the mix: unless it
    // is the bus that is soloed.
    if (track->edit.areAnyTracksSolo() && ! track->isSolo (true) && ! sends::isBus (*track))
    {
        const auto feeders = track->getInputTracks();
        if (std::none_of (feeders.begin(), feeders.end(), [] (te::Track* t) { return t->isSolo (true); }))
            return sends::feedsSoloedBus (send);
    }

    const std::scoped_lock lock (stemMutesLock);
    return tracksMutedForStems.count (track->itemID) > 0;
}

std::optional<bool> Exporter::userMute (const te::Track& track) const
{
    if (const auto found = mutesBefore.find (track.itemID); found != mutesBefore.end())
        return found->second;

    return std::nullopt;
}

void Exporter::start (te::Edit& e, const Settings& s, const juce::File& dest,
                      std::function<void (float)> onProgress,
                      std::function<void (juce::Result, juce::File)> onDone)
{
    jassert (! isBusy());

    edit = &e;
    destination = dest;
    outputs::sync (e);
    progressCallback = std::move (onProgress);
    doneCallback = std::move (onDone);
    written.clear();
    jobNames.clear();
    jobTracks.clear();
    causesFound.reset();
    mutesBefore.clear();
    cuts.clear();
    jobTags.clear();
    settings = s;

    const auto fail = [this] (const juce::String& message)
    {
        juce::MessageManager::callAsync ([alive = alive, done = doneCallback, message]
        {
            if (*alive)
                done (juce::Result::fail (message), {});
        });
    };

    const auto mp3 = s.format == "mp3";
    te::RenderSpecification base;
    base.format = mp3 ? te::RenderFormat::mp3 : s.format == "flac" ? te::RenderFormat::flac : te::RenderFormat::wav;
    base.sampleRate = s.sampleRate;
    base.bitDepth = mp3 ? 16 : s.bitDepth;
    base.dither = ! mp3 && s.bitDepth < 32; // dither when reducing to integer samples (LAME takes floats)

    if (mp3)
    {
        // Tracktion adds the MP3 writer only on request. Its quality index counts LAME's ten VBR
        // settings first, then the constant bit rates from 32 kb/s (te::LibLameEncoderAudioFormat).
        te::LAMEManager::registerAudioFormat (e.engine.getAudioFileFormatManager());
        static const int cbr[] { 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
        base.quality = 10 + (int) (std::find (std::begin (cbr), std::end (cbr), s.mp3Kbps) - std::begin (cbr));
    }
    base.includeTails = false;          // Label sets the length itself (below)
    base.usePlugins = true;
    base.useMasterPlugins = ! s.stems && ! s.track.has_value(); // stems, a bounce: the master's effects are for the whole mix
    base.channelLayout = "stereo";      // mono too: mixed down afterwards (cutPart)

    // The whole song, or exactly the range.
    const auto timesOf = [] (juce::Range<double> r)
    {
        return tracktion::TimeRange (tracktion::TimePosition::fromSeconds (r.getStart()), tracktion::TimePosition::fromSeconds (r.getEnd()));
    };
    base.time = timesOf (s.range.value_or (juce::Range<double> (0.0, songEnd (e, s))));

    if (s.loudnessTarget.has_value())
    {
        base.normaliseByLUFS = true;
        base.normaliseToLevelDb = (float) *s.loudnessTarget;
        base.limitTruePeak = true;
        base.truePeakCeilingDb = (float) s.truePeakCeilingDb;
    }

    std::vector<te::PlannedRenderJob> jobs;
    // The writer puts tags in WAV and MP3 files as it opens them; FLAC files get theirs afterwards (analyse).
    const auto tag = [&] (te::RenderSpecification& spec, const juce::String& part)
    {
        const auto tags = tagsFor (s, part);
        if (s.format != "flac")
            spec.metadata = tags;
        jobTags.push_back (s.format == "flac" ? tags : juce::StringPairArray());
    };
    const auto extension = mp3 ? ".mp3" : s.format == "flac" ? ".flac" : ".wav";

    // What a render that Label writes the files from is rendered as.
    const auto asMix = [] (te::RenderSpecification spec, const juce::File& file)
    {
        spec.format = te::RenderFormat::wav;
        spec.bitDepth = 32;
        spec.quality = 0;
        spec.dither = spec.normaliseByLUFS = spec.limitTruePeak = false;
        spec.destination = file;
        return spec;
    };
    finalSpec = base;
    const juce::Range<double> all (0.0, base.time->getLength().inSeconds());

    if (! s.parts.empty())
    {
        if (! destination.createDirectory())
            return fail ("Couldn't create the folder " + destination.getFullPathName());

        int number = 0;
        juce::Range<double> whole;
        const auto wholeMix = std::make_shared<juce::TemporaryFile> (".wav");
        for (const auto& part : s.parts)
        {
            const auto name = juce::String (++number).paddedLeft ('0', 2) + " " + part.name;
            cuts.push_back ({ name, part.range, destination.getNonexistentChildFile (juce::File::createLegalFileName (name).trim(), extension, false), tagsFor (s, part.name, number), wholeMix });
            whole = whole.getUnionWith (part.range);
        }

        // One render from the start of the song, cut afterwards (analyse): rendered one by one, a
        // reverb or a held note that crosses a marker would be missing from the next file.
        auto spec = asMix (base, wholeMix->getFile());
        spec.time = timesOf ({ 0.0, whole.getEnd() });

        auto job = te::createRenderJob (e, spec);
        if (! job.has_value())
            return fail ("Couldn't export: " + te::validateRenderSpecification (e, spec).getErrorMessage());

        jobNames.push_back ({});
        jobs.push_back (std::move (*job));
    }
    else if (s.stems)
    {
        if (! destination.createDirectory())
            return fail ("Couldn't create the folder " + destination.getFullPathName());

        auto tracks = stemTracks (e);
        if (! s.onlyTracks.empty())
            tracks.removeIf ([&] (te::AudioTrack* t) { return s.onlyTracks.count (t->itemID) == 0; });

        if (tracks.isEmpty())
            return fail ("There's nothing to export: no track has clips.");

        std::set<te::Track*> foldersDone;
        juce::StringArray taken; // this export's own files, not written yet: tracks can share a name

        for (auto* track : tracks)
        {
            auto spec = base;
            spec.tracks = { track->itemID };
            spec.includeSourceTracks = true; // a bus's senders play into it, unheard
            auto stemName = track->getName();

            if (auto* folder = folders::folderOf (*track); folder != nullptr && s.stemsByFolder)
            {
                // By folder: the folder's tracks that get a stem make one, through its fader and pan
                // (its muted tracks stay silent, as in the mix).
                if (! foldersDone.insert (folder).second)
                    continue;

                spec.tracks = { folder->itemID };
                for (auto* inside : folders::tracksIn (*folder))
                {
                    if (auto* audio = dynamic_cast<te::AudioTrack*> (inside); audio != nullptr && tracks.contains (audio))
                        spec.tracks.add (inside->itemID);
                    else
                        spec.mutedTracks.addIfNotAlreadyThere (inside->itemID);
                }
                stemName = folders::nameOf (*folder); // Label keeps folder names itself
            }
            else if (folder != nullptr)
            {
                // A track in a folder sounds as in the mix: through the folder's fader and pan, with
                // the folder's other tracks muted for this render only.
                spec.tracks = { folder->itemID, track->itemID }; // the folder renders the tracks listed
                for (auto* other : folders::tracksIn (*folder))
                    if (other != track)
                        spec.mutedTracks.addIfNotAlreadyThere (other->itemID);
            }

            // Into a bus: through its effects, fader and pan (and those of the bus it plays into),
            // without the bus's other tracks. What is sent to the bus is in the bus's own stem, so
            // this one listens only to what drives the track's own effects.
            juce::Array<te::EditItemID> buses;
            for (const auto& id : spec.tracks)
                if (auto* audio = dynamic_cast<te::AudioTrack*> (te::findTrackForID (e, id)))
                    for (auto* bus : outputs::busesAfter (*audio))
                        buses.addIfNotAlreadyThere (bus->itemID);
            if (! buses.isEmpty())
            {
                if (! sends::isBus (*track))
                {
                    spec.includeSourceTracks = false;
                    for (const auto& id : te::findStemSourceTracks (e, spec.tracks))
                        spec.mutedTracks.addIfNotAlreadyThere (id);
                }
                spec.tracks.addArray (buses);
            }

            if (sends::isBus (*track) && folders::folderOf (*track) == nullptr)
            {
                // What is sent to it, unheard. The tracks that play into it have stems of their own, any
                // send of theirs to it included.
                spec.includeSourceTracks = false;
                for (const auto& id : te::findStemSourceTracks (e, { track->itemID }))
                    if (auto* source = dynamic_cast<te::AudioTrack*> (te::findTrackForID (e, id)); source == nullptr || ! (outputs::busesAfter (*source).contains (track)))
                        spec.mutedTracks.addIfNotAlreadyThere (id);
            }

            auto name = juce::File::createLegalFileName (stemName).trim();
            if (name.isEmpty())
                name = "Track";

            spec.destination = destination.getNonexistentChildFile (name, extension, false);
            for (int n = 2; taken.contains (spec.destination.getFileName(), true); ++n)
                spec.destination = destination.getNonexistentChildFile (name + " (" + juce::String (n) + ")", extension, false);
            taken.add (spec.destination.getFileName());

            if (s.mono)
            {
                cuts.push_back ({ stemName, all, spec.destination, tagsFor (s, stemName), std::make_shared<juce::TemporaryFile> (".wav") });
                spec = asMix (spec, cuts.back().mix->getFile());
            }
            else
            {
                tag (spec, stemName);
            }

            if (auto job = te::createRenderJob (e, spec))
            {
                jobNames.push_back (stemName);
                jobTracks.push_back (track->itemID);
                jobs.push_back (std::move (*job));
            }
            else
            {
                return fail ("Couldn't export " + stemName + ": " + te::validateRenderSpecification (e, spec).getErrorMessage());
            }
        }

        // Remember how the user left each track muted: renders mute bus senders for a while.
        std::set<te::EditItemID> unmuted;
        for (auto* track : te::getAudioTracks (e))
        {
            mutesBefore[track->itemID] = track->isMuted (false);
            // In a muted folder it's silent in the mix, so its sends feed no bus stem either.
            auto* folder = folders::folderOf (*track);
            if (! track->isMuted (false) && (folder == nullptr || ! folder->isMuted (false)))
                unmuted.insert (track->itemID);
        }
        setTracksMutedForStems (std::move (unmuted));
    }
    else if (s.track.has_value())
    {
        // Bounce in place: the track alone, before its fader (and its folder's).
        auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (e, *s.track));

        if (track == nullptr)
            return fail ("That track no longer exists.");

        destination.getParentDirectory().createDirectory();
        destination.deleteFile();

        auto spec = base;
        spec.destination = destination;
        spec.tracks = { track->itemID };
        spec.includeSourceTracks = true; // a sidechain key track drives its effects, unheard
        spec.includeTails = true;        // reverbs and releases ring out, until they fall silent

        // In a folder, the folder renders the tracks listed (as for a stem); its other tracks
        // are muted for this render only.
        if (auto* folder = folders::folderOf (*track))
        {
            spec.tracks.add (folder->itemID);
            for (auto* other : folders::tracksIn (*folder))
            {
                if (other != track)
                {
                    spec.mutedTracks.addIfNotAlreadyThere (other->itemID);
                    mutesBefore[other->itemID] = other->isMuted (false); // what the UI and a save see meanwhile
                }
            }
        }

        // Its fader and pan, and its folder's fader (summing or VCA), are bypassed until the render
        // ends: the bounce is the sound going into them.
        const auto bypass = [this] (te::Plugin* p)
        {
            if (p != nullptr && p->isEnabled())
            {
                bypassed.push_back (p);
                p->state.setProperty (te::IDs::enabled, false, nullptr);
            }
        };

        bypass (track->getVolumePlugin());
        if (auto* folder = folders::folderOf (*track))
        {
            bypass (folder->pluginList.findFirstPluginOfType<te::VolumeAndPanPlugin>());
            bypass (folder->pluginList.findFirstPluginOfType<te::VCAPlugin>());
        }

        auto job = te::createRenderJob (e, spec);

        if (! job.has_value())
        {
            restoreBypassed();
            return fail ("Couldn't bounce " + track->getName() + ": " + te::validateRenderSpecification (e, spec).getErrorMessage());
        }

        jobNames.push_back (track->getName());
        jobs.push_back (std::move (*job));
    }
    else
    {
        // The writer opens files without truncating them: re-exporting over an existing file
        // (already confirmed in the save dialog) would leave the old header and data behind.
        destination.getParentDirectory().createDirectory();
        destination.deleteFile();

        auto spec = base;
        spec.destination = destination;

        // A range is cut from the song played from its start, as a section is: rendered on its own, a
        // reverb or an echo from before it would be missing.
        const auto fromStart = s.range.has_value() && s.range->getStart() > 0.0;

        if (s.mono || fromStart)
        {
            cuts.push_back ({ destination.getFileNameWithoutExtension(), fromStart ? *s.range : all, destination, tagsFor (s), std::make_shared<juce::TemporaryFile> (".wav") });
            spec = asMix (base, cuts.back().mix->getFile());

            if (fromStart)
                spec.time = timesOf ({ 0.0, s.range->getEnd() });
        }
        else
        {
            tag (spec, {});
        }

        auto job = te::createRenderJob (e, spec);

        if (! job.has_value())
            return fail ("Couldn't export: " + te::validateRenderSpecification (e, spec).getErrorMessage());

        jobNames.push_back (destination.getFileNameWithoutExtension());
        jobs.push_back (std::move (*job));
    }

    queue = std::make_unique<te::RenderQueue>();
    queue->addJobs (std::move (jobs));
    queue->onFinished = [this] { finishRendering(); };
    queue->start();
    startTimerHz (10);
}

void Exporter::cancel()
{
    if (queue != nullptr)
        queue->cancelAll();

    abortAnalysis = true;
}

void Exporter::timerCallback()
{
    if (! progressCallback)
        return;

    if (queue != nullptr)
    {
        // Rendering is 90 % of the work, measuring the files the rest.
        const auto& jobs = queue->getJobs();
        float done = 0;

        for (const auto& job : jobs)
            done += job->getState() == te::RenderQueue::Job::State::active ? job->getProgress()
                  : job->getState() == te::RenderQueue::Job::State::pending ? 0.0f : 1.0f;

        progressCallback (0.9f * done / (float) std::max<size_t> (1, jobs.size()));
    }
}

void Exporter::finishRendering()
{
    // Called on the message thread once every job has finished, failed or been cancelled.
    stopTimer();

    juce::String error;
    bool cancelled = false;

    for (size_t i = 0; i < queue->getJobs().size(); ++i)
    {
        const auto& job = queue->getJobs()[i];

        switch (job->getState())
        {
            case te::RenderQueue::Job::State::completed:
                written.push_back ({ i < jobNames.size() ? jobNames[i] : job->getName(), job->getFile(), {}, {}, {}, {}, i < jobTags.size() ? jobTags[i] : juce::StringPairArray(),
                                    i < jobTracks.size() ? jobTracks[i] : te::EditItemID(), {} });
                break;
            case te::RenderQueue::Job::State::cancelled:
                cancelled = true;
                break;
            default:
                if (error.isEmpty())
                    error = job->getError().isNotEmpty() ? job->getError() : juce::String ("The export failed.");
                break;
        }
    }

    // Deleting the queue releases its jobs, which unmutes any track a stem render muted.
    juce::MessageManager::callAsync ([this, alive = alive, cancelled, error]
    {
        if (! *alive)
            return;

        queue.reset();
        mutesBefore.clear();
        setTracksMutedForStems ({});
        restoreBypassed();

        if (cancelled || error.isNotEmpty())
        {
            written.clear();
            cuts.clear();
            return doneCallback (juce::Result::fail (cancelled ? juce::String ("The export was cancelled.") : error), {});
        }

        analyse();
    });
}

void Exporter::analyse()
{
    // Measuring reads every file again: on a thread of its own, so the UI stays responsive.
    if (analysis.joinable())
        analysis.join();

    analysing = true;
    abortAnalysis = false;

    auto files = written;
    auto& engine = edit->engine;

    analysis = std::thread ([this, files, &engine, alive = alive]() mutable
    {
        juce::String failed;

        if (! cuts.empty())
        {
            files.clear();
            std::unique_ptr<juce::AudioFormatReader> mix;
            juce::TemporaryFile* open = nullptr;

            for (const auto& cut : cuts)
            {
                if (open != cut.mix.get())
                {
                    open = cut.mix.get();
                    mix.reset (te::AudioFileUtils::createReaderFor (engine, open->getFile()));
                }

                files.push_back ({ cut.name, cut.file, {}, {}, {}, {}, settings.format == "flac" ? cut.tags : juce::StringPairArray(), {}, {} });
                if (mix == nullptr || ! cutPart (engine, *mix, cut.range, cut.file, cut.tags, settings, finalSpec, abortAnalysis))
                {
                    failed = cut.name;
                    break;
                }
            }

            // Stopped or failed on the way: no half set of files.
            if (failed.isNotEmpty())
            {
                for (const auto& f : files)
                    f.file.deleteFile();
                files.clear();
            }
        }

        te::AudioAnalysisOptions options;
        options.envelope = false;
        options.spectrum = options.stereo = options.spectrogram = settings.fullAnalysis;
        options.shouldAbort = [this] { return abortAnalysis.load(); };

        std::optional<causes::Report> found;
        if (settings.causes)
            found = causesAmong (engine, files, options.shouldAbort);
        else for (auto& f : files)
        {
            if (abortAnalysis)
                break;

            // Without its tags the file is still the song: not a reason to fail.
            flactags::write (f.file, f.tags);

            if (auto result = te::analyseAudioFile (engine, f.file, options))
            {
                const auto levels = levelsOf (*result);
                f.integratedLufs = levels["integratedLufs"];
                f.truePeakDb = levels["truePeakDb"];
                f.loudnessRangeLu = levels["loudnessRangeLu"];
                f.maxShortTermLufs = levels["maxShortTermLufs"];
                if (settings.fullAnalysis)
                    f.analysis = *result;
            }
        }

        juce::MessageManager::callAsync ([this, files, failed, alive, found]
        {
            if (! *alive)
                return;

            if (analysis.joinable())
                analysis.join();

            analysing = false;
            cuts.clear(); // and the mixes they were written from
            const auto cancelled = abortAnalysis.load();
            written = cancelled ? std::vector<Written>() : files;
            causesFound = found;

            if (failed.isNotEmpty() && ! cancelled)
                return doneCallback (juce::Result::fail ("Couldn't write " + failed + "."), {});

            if (progressCallback && ! cancelled)
                progressCallback (1.0f);

            doneCallback (cancelled ? juce::Result::fail ("The export was cancelled.") : juce::Result::ok(), cancelled ? juce::File() : destination);
        });
    });
}

} // namespace label
