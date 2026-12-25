#include "daw/DawProject.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Controllers.h"
#include "daw/Folders.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/Outputs.h"
#include "daw/PitchEdits.h"
#include "daw/Sends.h"
#include "daw/StoredZip.h"
#include "daw/Tempo.h"
#include "daw/Vocals.h"
#include "daw/WarpMarkers.h"

#include <cmath>
#include <map>

namespace label::dawproject
{

using tracktion::BeatDuration;
using tracktion::TimeDuration;
using tracktion::TimePosition;

namespace
{
    /** Shorter than this (seconds) isn't worth a clip or a note. */
    constexpr double shortest = 0.002;

    juce::String number (double value)
    {
        if (std::abs (value) < 1.0e-9)
            return "0";
        auto text = juce::String (value, 9);
        return text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    }

    juce::String colourOf (juce::Colour colour)     { return "#" + colour.toDisplayString (false); }

    double gainOf (float faderPosition)
    {
        return te::dbToGain (te::volumeFaderPositionToDB (faderPosition));
    }

    double panOf (float pan)                        { return juce::jlimit (0.0, 1.0, 0.5 * (1.0 + (double) pan)); }

    struct Reader
    {
        explicit Reader (te::Edit& e)
            : edit (e), tempos (e.tempoSequence), quarters (4.0 / juce::jmax (1, tempo::denominatorOf (e))) {}

        te::Edit& edit;
        const te::TempoSequence& tempos;
        const double quarters;          ///< quarter notes in one of the song's beats

        juce::StringArray leftOut;
        std::vector<Media> media;
        bool hasTracks = false;

        /** A control in the file, and the parameter whose curve moves it. */
        struct Control
        {
            juce::String id, unit;
            te::AutomatableParameter* parameter = nullptr;
            double (*valueOf) (float) = nullptr;
        };

        double at (TimePosition time) const         { return tempos.toBeats (time).inBeats() * quarters; }

        void leave (const char* what)               { leftOut.addIfNotAlreadyThere (what); }

        static juce::String idOf (const char* kind, const te::EditItem& item)
        {
            return kind + item.itemID.toString();
        }

        //==============================================================================
        /** <Volume> or <Pan>, and a note of it for the automation. */
        void addControl (juce::XmlElement& parent, const char* tag, const juce::String& id, const char* unit,
                         te::AutomatableParameter& parameter, double (*valueOf) (float), std::vector<Control>& controls)
        {
            auto* xml = parent.createNewChildElement (tag);
            xml->setAttribute ("id", id);
            xml->setAttribute ("unit", unit);
            xml->setAttribute ("value", number (valueOf (automation::userValueOf (parameter))));
            xml->setAttribute ("min", "0");
            if (juce::String (tag) == "Pan")
                xml->setAttribute ("max", "1");
            controls.push_back ({ id, unit, &parameter, valueOf });
        }

        /** The curve as straight lines. A fader's curve is straight in fader positions, not in
            gain, and Label's curves can bend: those get points in between until they're close. */
        void addPoints (juce::XmlElement& lanes, const Control& control)
        {
            auto& curve = control.parameter->getCurve();
            const auto count = curve.getNumPoints();
            if (count == 0)
                return;

            auto* points = lanes.createNewChildElement ("Points");
            points->setAttribute ("unit", control.unit);
            points->createNewChildElement ("Target")->setAttribute ("parameter", control.id);

            const auto add = [&] (double time, double value)
            {
                auto* p = points->createNewChildElement ("RealPoint");
                p->setAttribute ("time", number (at (TimePosition::fromSeconds (time))));
                p->setAttribute ("value", number (value));
                p->setAttribute ("interpolation", "linear");
            };
            const auto valueAt = [&] (double time)
            {
                return control.valueOf (curve.getValueAt (TimePosition::fromSeconds (time), control.parameter->getCurrentBaseValue()));
            };
            const std::function<void (double, double, double, double, int)> between = [&] (double from, double a, double to, double b, int deep)
            {
                const auto middle = 0.5 * (from + to);
                const auto value = valueAt (middle), quarter = valueAt (0.5 * (from + middle)), last = valueAt (0.5 * (middle + to));
                const auto off = juce::jmax (std::abs (value - 0.5 * (a + b)), std::abs (quarter - (0.75 * a + 0.25 * b)), std::abs (last - (0.25 * a + 0.75 * b)));
                if (deep == 0 || to - from < 0.005 || off < 0.004)
                    return;
                between (from, a, middle, value, deep - 1);
                add (middle, value);
                between (middle, value, to, b, deep - 1);
            };

            for (int i = 0; i < count; ++i)
            {
                const auto time = curve.getPointTime (i).inSeconds();
                const auto value = control.valueOf (curve.getPointValue (i));
                add (time, value);
                if (i + 1 < count)
                    between (time, value, curve.getPointTime (i + 1).inSeconds(), control.valueOf (curve.getPointValue (i + 1)), 6);
            }
        }

        //==============================================================================
        /** The file's name in the ZIP: plain letters only, and no two the same. */
        juce::String pathFor (const juce::String& fileName, const juce::String& extension) const
        {
            auto stem = fileName.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ._-()").trim().trimCharactersAtEnd (".").substring (0, 80);
            if (stem.isEmpty())
                stem = "Audio";
            for (int n = 1;; ++n)
            {
                const auto path = "audio/" + stem + (n > 1 ? " " + juce::String (n) : juce::String()) + extension;
                if (std::none_of (media.begin(), media.end(), [&] (const Media& m) { return m.path.equalsIgnoreCase (path); }))
                    return path;
            }
        }

        const Media& mediaFor (te::WaveAudioClip& clip)
        {
            Media wanted { clip.getSourceFileReference().getFile(), {}, clip.getIsReversed(), clip.getGainDB() };
            if (std::abs (wanted.gainDb) < 0.01f)
                wanted.gainDb = 0;
            for (const auto& m : media)
                if (m.source == wanted.source && m.reversed == wanted.reversed && std::abs (m.gainDb - wanted.gainDb) < 0.01f)
                    return m;

            wanted.path = pathFor (wanted.source.getFileNameWithoutExtension() + (wanted.reversed ? " reversed" : ""),
                                   wanted.isRemade() ? juce::String (".wav") : wanted.source.getFileExtension().toLowerCase());
            media.push_back (wanted);
            return media.back();
        }

        juce::XmlElement* newClip (juce::XmlElement& clips, te::Clip& clip, tracktion::TimeRange time)
        {
            auto* xml = clips.createNewChildElement ("Clip");
            xml->setAttribute ("name", clip.getName());
            xml->setAttribute ("time", number (at (time.getStart())));
            xml->setAttribute ("duration", number (at (time.getEnd()) - at (time.getStart())));
            if (clip.isMuted())
                xml->setAttribute ("enable", "false");
            return xml;
        }

        void addAudioClip (juce::XmlElement& clips, te::WaveAudioClip& clip)
        {
            const auto info = te::AudioFile (edit.engine, clip.getSourceFileReference().getFile()).getInfo();
            if (info.sampleRate <= 0 || info.lengthInSamples <= 0)
                return leave ("missing");
            if (std::abs (clipstretch::pitchOf (clip)) > 1.0e-6)
                leave ("pitch");

            const auto fileLength = (double) info.lengthInSamples / info.sampleRate;
            const auto path = mediaFor (clip).path;
            const auto position = clip.getPosition();
            const auto place = position.time;

            // Where moments of the file are in the clip's content: in quarter notes for one that
            // follows the tempo (warped or not), else in seconds at the clip's own speed.
            const auto follows = cliptempo::follows (clip);
            const auto speed = follows ? 1.0 : cliptempo::speedOf (clip);
            std::vector<std::pair<double, double>> warps; // content, file
            if (follows)
            {
                const auto perSecond = cliptempo::bpmOf (clip) / 60.0;
                warps.push_back ({ warp::atOf (clip, 0.0) * perSecond, 0.0 });
                for (const auto& marker : warp::markersOf (clip))
                    if (marker.source > 0.0 && marker.source < fileLength)
                        warps.push_back ({ marker.at * perSecond, marker.source });
                warps.push_back ({ warp::atOf (clip, fileLength) * perSecond, fileLength });
            }
            else if (std::abs (speed - 1.0) > 1.0e-6)
                warps = { { 0.0, 0.0 }, { fileLength / speed, fileLength } };

            // One pass after another for a clip that repeats, else one: where it is in the song,
            // and where in the content it starts.
            struct Pass { tracktion::TimeRange time; double from; };
            std::vector<Pass> passes;
            const auto unit = follows ? quarters : 1.0;
            if (const auto loop = cliploop::loopOf (clip); loop.has_value() && loop->length > 1.0e-6)
            {
                auto start = place.getStart();
                for (auto phase = loop->phase; start < place.getEnd() - TimeDuration::fromSeconds (shortest); phase = 0)
                {
                    const auto left = loop->length - phase;
                    const auto end = follows ? tempos.toTime (tempos.toBeats (start) + BeatDuration::fromBeats (left)) : start + TimeDuration::fromSeconds (left);
                    if (end <= start)
                        break;
                    passes.push_back ({ { start, juce::jmin (end, place.getEnd()) }, (loop->start + phase) * unit });
                    start = end;
                }
            }
            else
            {
                const auto offset = position.getOffset().inSeconds();
                passes.push_back ({ place, follows ? offset * tempos.getBeatsPerSecondAt (place.getStart()) * quarters : offset });
            }

            for (size_t i = 0; i < passes.size(); ++i)
            {
                const auto& pass = passes[i];
                auto* xml = newClip (clips, clip, pass.time);
                xml->setAttribute ("contentTimeUnit", follows ? "beats" : "seconds");
                xml->setAttribute ("playStart", number (pass.from));

                const auto in = i == 0 ? clip.getFadeIn().inSeconds() : 0.0;
                const auto out = i + 1 == passes.size() ? clip.getFadeOut().inSeconds() : 0.0;
                if (in > 0 || out > 0)
                {
                    xml->setAttribute ("fadeTimeUnit", "seconds");
                    xml->setAttribute ("fadeInTime", number (in));
                    xml->setAttribute ("fadeOutTime", number (out));
                }

                auto* holder = xml;
                if (! warps.empty())
                {
                    holder = xml->createNewChildElement ("Warps");
                    holder->setAttribute ("timeUnit", follows ? "beats" : "seconds");
                    holder->setAttribute ("contentTimeUnit", "seconds");
                }

                auto* audio = holder->createNewChildElement ("Audio");
                audio->setAttribute ("timeUnit", "seconds");
                audio->setAttribute ("duration", number (fileLength));
                audio->setAttribute ("channels", (int) info.numChannels);
                audio->setAttribute ("sampleRate", juce::roundToInt (info.sampleRate));
                if (! warps.empty())
                    audio->setAttribute ("algorithm", "stretch");
                audio->createNewChildElement ("File")->setAttribute ("path", path);

                for (const auto& [content, file] : warps)
                {
                    auto* w = holder->createNewChildElement ("Warp");
                    w->setAttribute ("time", number (content));
                    w->setAttribute ("contentTime", number (file));
                }
            }
        }

        //==============================================================================
        /** A MIDI clip as it's heard: the notes and controllers inside it, repeats written out. */
        void addMidiClip (juce::XmlElement& clips, te::MidiClip& clip)
        {
            const auto place = clip.getPosition().time;
            const auto start = at (place.getStart());
            auto* xml = newClip (clips, clip, place);
            xml->setAttribute ("contentTimeUnit", "beats");
            xml->setAttribute ("playStart", "0");

            auto notes = std::make_unique<juce::XmlElement> ("Notes");
            for (auto* note : clip.getSequenceLooped().getNotes())
            {
                const auto range = cliploop::loopedNoteTime (*note, clip).getIntersectionWith (place);
                if (note->isMute() || range.getLength().inSeconds() < shortest)
                    continue;
                auto* n = notes->createNewChildElement ("Note");
                n->setAttribute ("time", number (at (range.getStart()) - start));
                n->setAttribute ("duration", number (at (range.getEnd()) - at (range.getStart())));
                n->setAttribute ("channel", 0);
                n->setAttribute ("key", note->getNoteNumber());
                n->setAttribute ("vel", number (juce::jlimit (1, 127, note->getVelocity()) / 127.0));
            }

            // Each controller lane: the value in effect at the clip's start, then its changes.
            std::map<int, std::map<double, double>> lanes; // type -> time -> value (0 to 1)
            std::map<int, std::pair<double, double>> before;
            for (auto* e : clip.getSequenceLooped().getControllerEvents())
            {
                const auto type = e->getType();
                if (controllers::laneOf (type).isEmpty())
                    continue;
                const auto value = type == te::MidiControllerEvent::pitchWheelType ? juce::jlimit (0, 16383, e->getControllerValue()) / 16384.0
                                                                                   : juce::jlimit (0, 127, e->getControllerValue() >> 7) / 127.0;
                const auto time = cliploop::loopedEventTime (*e, clip);
                if (time >= place.getEnd())
                    continue;
                if (time >= place.getStart())
                    lanes[type][at (time) - start] = value;
                else if (const auto found = before.find (type); found == before.end() || time.inSeconds() >= found->second.first)
                    before[type] = { time.inSeconds(), value };
            }
            for (const auto& [type, latest] : before)
                lanes[type].emplace (0.0, latest.second);

            if (lanes.empty())
                return xml->addChildElement (notes.release());

            auto* holder = xml->createNewChildElement ("Lanes");
            holder->addChildElement (notes.release());
            for (const auto& [type, events] : lanes)
            {
                auto* points = holder->createNewChildElement ("Points");
                points->setAttribute ("unit", "normalized");
                auto* target = points->createNewChildElement ("Target");
                const auto bend = type == te::MidiControllerEvent::pitchWheelType;
                target->setAttribute ("expression", bend ? "pitchBend" : "channelController");
                target->setAttribute ("channel", 0);
                if (! bend)
                    target->setAttribute ("controller", type);
                for (const auto& [time, value] : events)
                {
                    auto* p = points->createNewChildElement ("RealPoint");
                    p->setAttribute ("time", number (time));
                    p->setAttribute ("value", number (value));
                    p->setAttribute ("interpolation", "hold");
                }
            }
        }

        //==============================================================================
        /** A track's lanes in the arrangement: its clips and its curves. */
        void addLanes (juce::XmlElement& arrangement, const juce::String& trackId, te::AudioTrack* track, const std::vector<Control>& controls)
        {
            auto lanes = std::make_unique<juce::XmlElement> ("Lanes");
            lanes->setAttribute ("id", "lanes-" + trackId);
            lanes->setAttribute ("track", trackId);

            if (track != nullptr && ! track->getClips().isEmpty())
            {
                auto* clips = lanes->createNewChildElement ("Clips");
                for (auto* clip : track->getClips())
                {
                    if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                        addAudioClip (*clips, *wave);
                    else if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                        addMidiClip (*clips, *midi);
                }
            }
            for (const auto& control : controls)
                addPoints (*lanes, control);

            if (lanes->getNumChildElements() > 0)
                arrangement.addChildElement (lanes.release());
        }

        juce::XmlElement* newTrack (juce::XmlElement& parent, const juce::String& id, const juce::String& name, const char* contents)
        {
            auto* xml = parent.createNewChildElement ("Track");
            xml->setAttribute ("id", id);
            xml->setAttribute ("name", name);
            xml->setAttribute ("contentType", contents);
            xml->setAttribute ("loaded", "true");
            return xml;
        }

        juce::XmlElement* newChannel (juce::XmlElement& track, const juce::String& id, const char* role, const juce::String& destination)
        {
            auto* xml = track.createNewChildElement ("Channel");
            xml->setAttribute ("id", id);
            xml->setAttribute ("role", role);
            xml->setAttribute ("audioChannels", 2);
            if (destination.isNotEmpty())
                xml->setAttribute ("destination", destination);
            return xml;
        }

        void addMute (juce::XmlElement& channel, const juce::String& id, bool muted)
        {
            auto* xml = channel.createNewChildElement ("Mute");
            xml->setAttribute ("id", id);
            xml->setAttribute ("value", muted ? "true" : "false");
        }

        void addAudioTrack (juce::XmlElement& parent, juce::XmlElement& arrangement, te::AudioTrack& track, const juce::String& destination)
        {
            hasTracks = true;
            const auto kind = instruments::kindOf (track);
            const auto bus = sends::isBus (track);
            const auto id = idOf ("track", track);
            auto* xml = newTrack (parent, id, track.getName(), ! bus && (kind == "instrument" || kind == "vocal") ? "notes" : "audio");
            if (! track.getColour().isTransparent())
                xml->setAttribute ("color", colourOf (track.getColour()));

            auto* channel = newChannel (*xml, idOf ("channel", track), bus ? "effect" : "regular", destination);
            if (auto* into = outputs::busOf (track))
                channel->setAttribute ("destination", idOf ("channel", *into));
            if (track.isSolo (false))
                channel->setAttribute ("solo", "true");

            std::vector<Control> controls;
            auto* fader = track.getVolumePlugin();
            addMute (*channel, idOf ("mute", track), track.isMuted (false));
            if (fader != nullptr)
                addControl (*channel, "Pan", idOf ("pan", track), "normalized", *fader->panParam, panOf, controls);

            if (const auto list = sends::sendsOf (track); ! list.isEmpty())
            {
                auto* all = channel->createNewChildElement ("Sends");
                for (auto* send : list)
                {
                    te::AudioTrack* to = nullptr;
                    for (auto* t : te::getAudioTracks (edit))
                        if (sends::isBus (*t) && sends::busNumberOf (*t) == send->getBusNumber())
                            to = t;
                    if (to == nullptr)
                        continue;
                    auto* s = all->createNewChildElement ("Send");
                    s->setAttribute ("id", idOf ("send", *send));
                    s->setAttribute ("destination", idOf ("channel", *to));
                    s->setAttribute ("type", channel::isPreFader (*send) ? "pre" : "post");
                    addControl (*s, "Volume", idOf ("level", *send), "linear", *send->gain, gainOf, controls);
                }
            }
            if (fader != nullptr)
                addControl (*channel, "Volume", idOf ("volume", track), "linear", *fader->volParam, gainOf, controls);

            if (kind == "vocal")
                leave ("voices");
            if (! instruments::userPlugins (track).isEmpty())
                leave ("plugins");
            if (std::abs (channel::trimDbOf (track)) > 0.01f || channel::isInverted (track))
                leave ("trim");

            addLanes (arrangement, id, &track, controls);
        }

        void addTracks (juce::XmlElement& parent, juce::XmlElement& arrangement, te::FolderTrack* in, const juce::String& destination)
        {
            for (auto* t : folders::tracksInOrder (edit))
            {
                if (t->getParentFolderTrack() != in)
                    continue;

                if (auto* track = dynamic_cast<te::AudioTrack*> (t))
                    addAudioTrack (parent, arrangement, *track, destination);
                else if (auto* folder = dynamic_cast<te::FolderTrack*> (t))
                {
                    hasTracks = true;
                    const auto id = idOf ("track", *folder);
                    const auto vca = folders::isVca (*folder);
                    auto* xml = newTrack (parent, id, folders::nameOf (*folder), "tracks");
                    if (! folder->getColour().isTransparent())
                        xml->setAttribute ("color", colourOf (folder->getColour()));
                    auto* channel = newChannel (*xml, idOf ("channel", *folder), vca ? "vca" : "submix", vca ? juce::String() : destination);
                    if (auto* into = outputs::busOf (*folder))
                        channel->setAttribute ("destination", idOf ("channel", *into));
                    if (folder->isSolo (false))
                        channel->setAttribute ("solo", "true");
                    addMute (*channel, idOf ("mute", *folder), folder->isMuted (false));

                    std::vector<Control> controls;
                    if (auto* vp = folders::volumeOf (*folder))
                        addControl (*channel, "Pan", idOf ("pan", *folder), "normalized", *vp->panParam, panOf, controls);
                    if (auto* fader = folders::faderOf (*folder))
                        addControl (*channel, "Volume", idOf ("volume", *folder), "linear", *fader, gainOf, controls);
                    addLanes (arrangement, id, nullptr, controls);

                    // A VCA's tracks play straight on to where the folder is; it only moves their faders.
                    addTracks (*xml, arrangement, folder, vca ? destination : idOf ("channel", *folder));
                }
            }
        }

        //==============================================================================
        juce::XmlElement* newTimeline (juce::XmlElement& arrangement, const char* tag, const char* target)
        {
            auto* xml = arrangement.createNewChildElement (tag);
            xml->setAttribute ("timeUnit", "beats");
            if (target != nullptr)
                xml->createNewChildElement ("Target")->setAttribute ("parameter", target);
            return xml;
        }

        juce::String project()
        {
            juce::XmlElement root ("Project");
            root.setAttribute ("version", "1.0");
            auto* app = root.createNewChildElement ("Application");
            app->setAttribute ("name", LABEL_PRODUCT_NAME);
            app->setAttribute ("version", LABEL_PRODUCT_VERSION);

            const auto changes = tempo::changesOf (edit);
            const auto meters = tempo::metersOf (edit);
            const auto denominator = tempo::denominatorOf (edit);

            auto* transport = root.createNewChildElement ("Transport");
            auto* bpm = transport->createNewChildElement ("Tempo");
            bpm->setAttribute ("id", "tempo");
            bpm->setAttribute ("unit", "bpm");
            bpm->setAttribute ("value", number (changes.empty() ? 120.0 : changes.front().bpm));
            auto* meter = transport->createNewChildElement ("TimeSignature");
            meter->setAttribute ("id", "meter");
            meter->setAttribute ("numerator", meters.empty() ? 4 : meters.front().numerator);
            meter->setAttribute ("denominator", denominator);

            auto* structure = root.createNewChildElement ("Structure");
            auto* arrangement = root.createNewChildElement ("Arrangement");
            arrangement->setAttribute ("id", "arrangement");
            auto* lanes = arrangement->createNewChildElement ("Lanes");
            lanes->setAttribute ("id", "song");
            lanes->setAttribute ("timeUnit", "beats");

            const juce::String master ("channel-master");
            addTracks (*structure, *lanes, nullptr, master);

            auto* masterTrack = newTrack (*structure, "track-master", "Master", "audio notes");
            auto* channel = newChannel (*masterTrack, master, "master", {});
            std::vector<Control> controls;
            if (auto fader = edit.getMasterVolumePlugin())
            {
                addControl (*channel, "Pan", "pan-master", "normalized", *fader->panParam, panOf, controls);
                addControl (*channel, "Volume", "volume-master", "linear", *fader->volParam, gainOf, controls);
            }
            addLanes (*lanes, "track-master", nullptr, controls);
            for (auto* plugin : edit.getMasterPluginList())
                if (dynamic_cast<te::VolumeAndPanPlugin*> (plugin) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (plugin) == nullptr)
                    leave ("plugins");

            if (const auto list = markers::listOf (edit); ! list.empty())
            {
                auto* xml = newTimeline (*arrangement, "Markers", nullptr);
                for (const auto& marker : list)
                {
                    auto* m = xml->createNewChildElement ("Marker");
                    m->setAttribute ("time", number (marker.beat * quarters));
                    m->setAttribute ("name", marker.name);
                    if (marker.colour.isNotEmpty())
                        m->setAttribute ("color", colourOf (markers::shadeOf (marker.colour)));
                }
            }
            if (changes.size() > 1)
            {
                auto* xml = newTimeline (*arrangement, "TempoAutomation", "tempo");
                xml->setAttribute ("unit", "bpm");
                for (const auto& change : changes)
                {
                    auto* p = xml->createNewChildElement ("RealPoint");
                    p->setAttribute ("time", number (change.beat * quarters));
                    p->setAttribute ("value", number (change.bpm));
                    p->setAttribute ("interpolation", change.ramp ? "linear" : "hold");
                }
            }
            if (meters.size() > 1)
            {
                auto* xml = newTimeline (*arrangement, "TimeSignatureAutomation", "meter");
                for (const auto& m : meters)
                {
                    auto* p = xml->createNewChildElement ("TimeSignaturePoint");
                    p->setAttribute ("time", number (m.beat * quarters));
                    p->setAttribute ("numerator", m.numerator);
                    p->setAttribute ("denominator", denominator);
                }
            }
            return root.toString();
        }
    };

    /** The source as the clip plays it: a 32-bit float WAV, turned round and at its gain. */
    juce::Result remake (const Media& media, const juce::File& target, juce::AudioFormatManager& formats, const std::function<bool()>& stop)
    {
        const auto failed = juce::Result::fail ("Couldn't make a copy of " + media.source.getFileName() + " for the export.");
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (media.source));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return juce::Result::fail (media.source.getFileName() + " can't be read.");

        const auto channels = (int) reader->numChannels;
        std::unique_ptr<juce::OutputStream> out = target.createOutputStream();
        if (out == nullptr)
            return failed;
        const auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions {}
                                                                              .withSampleRate (reader->sampleRate)
                                                                              .withNumChannels (channels)
                                                                              .withBitsPerSample (32)
                                                                              .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr)
            return failed;

        constexpr int blockSize = 65536;
        juce::AudioBuffer<float> block (channels, blockSize);
        const auto gain = juce::Decibels::decibelsToGain (media.gainDb, -200.0f);
        for (juce::int64 done = 0; done < reader->lengthInSamples;)
        {
            if (stop != nullptr && stop())
                return juce::Result::fail ("Stopped.");
            const auto count = (int) juce::jmin ((juce::int64) blockSize, reader->lengthInSamples - done);
            const auto from = media.reversed ? reader->lengthInSamples - done - count : done;
            if (! reader->read (&block, 0, count, from, true, true))
                return failed;
            if (media.reversed)
                block.reverse (0, count);
            block.applyGain (0, count, gain);
            if (! writer->writeFromAudioSampleBuffer (block, 0, count))
                return failed;
            done += count;
        }
        return juce::Result::ok();
    }

    /** Files no other thread holds the path of (JUCE writes into a shared path's memory). */
    juce::File ownCopy (const juce::File& file)
    {
        return juce::File (juce::String::fromUTF8 (file.getFullPathName().toRawUTF8()));
    }
}

bool Media::isRemade() const
{
    // MP3, Ogg and the like go as WAV: programs disagree on where such a file's sound starts.
    return reversed || gainDb != 0.0f || ! source.hasFileExtension ("wav;aif;aiff;flac");
}

std::optional<Song> read (te::Edit& edit, juce::String& error)
{
    Reader reader (edit);
    Song song;
    song.project = reader.project();
    if (! reader.hasTracks)
    {
        error = "There's nothing to export yet: the song has no tracks.";
        return {};
    }

    juce::XmlElement metadata ("MetaData");
    metadata.createNewChildElement ("Title")->addTextElement (edit.getName());
    song.metadata = metadata.toString();
    song.media = std::move (reader.media);
    for (auto& media : song.media)
        media.source = ownCopy (media.source);
    song.leftOut = reader.leftOut;
    return song;
}

juce::Result write (const Song& song, const juce::File& target, juce::AudioFormatManager& formats, const std::function<bool()>& stop)
{
    // Written beside the target, then moved in place: a failed export leaves the old file alone.
    juce::TemporaryFile temporary (target);
    {
        juce::FileOutputStream out (temporary.getFile());
        if (out.failedToOpen())
            return juce::Result::fail ("Couldn't write " + target.getFullPathName() + ". Choose another folder.");

        const auto couldnt = [&]
        {
            return juce::Result::fail (out.getStatus().failed() ? "Couldn't write " + target.getFullPathName() + ": " + out.getStatus().getErrorMessage()
                                                                : "Couldn't write " + target.getFullPathName() + ". Is the disk full, or the song's audio over 4 GB?");
        };

        StoredZip zip (out);
        for (const auto& [name, text] : { std::pair { "project.xml", song.project }, std::pair { "metadata.xml", song.metadata } })
        {
            juce::MemoryInputStream in (text.toRawUTF8(), text.getNumBytesAsUTF8(), false);
            if (! zip.add (in, name))
                return couldnt();
        }

        for (const auto& media : song.media)
        {
            juce::TemporaryFile remade (target, juce::TemporaryFile::useHiddenFile);
            auto source = media.source;
            if (media.isRemade())
            {
                if (const auto made = remake (media, remade.getFile(), formats, stop); made.failed())
                    return made;
                source = remade.getFile();
            }

            juce::FileInputStream in (source);
            if (in.failedToOpen())
                return juce::Result::fail (media.source.getFileName() + " can't be read.");
            if (! zip.add (in, media.path, stop))
                return stop != nullptr && stop() ? juce::Result::fail ("Stopped.") : couldnt();
        }

        if (! zip.finish())
            return couldnt();
    }
    if (! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Couldn't replace " + target.getFullPathName() + ". Is it open in another program?");
    return juce::Result::ok();
}

} // namespace label::dawproject
