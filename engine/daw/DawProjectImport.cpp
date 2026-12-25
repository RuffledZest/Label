#include "daw/DawProjectImport.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Controllers.h"
#include "daw/Folders.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/Outputs.h"
#include "daw/PlainAudio.h"
#include "daw/Sends.h"
#include "daw/Tempo.h"
#include "daw/WarpMarkers.h"

#include <cmath>
#include <set>

namespace label::dawproject
{

using tracktion::BeatDuration;
using tracktion::BeatPosition;
using tracktion::TimeDuration;
using tracktion::TimePosition;

namespace
{
    /** Shorter than this (seconds) isn't worth a clip or a note. */
    constexpr double shortest = 0.002;
    /** Later than this (seconds or quarter notes) is a broken file, not a song. */
    constexpr double farthest = 1.0e6;
    /** A file can say a tiny loop repeats for hours, inside another that does: no more than this
        many repeats and notes are written out, so a broken file can't hang the window. */
    constexpr int maxPasses = 20000, maxNotes = 500000, maxDepth = 24;
    constexpr juce::int64 maxXmlBytes = 256 * 1024 * 1024;

    //==============================================================================
    /** A number from the file: `otherwise` for one that's missing or makes no sense. */
    double num (const juce::XmlElement& xml, const char* name, double otherwise = 0.0)
    {
        if (! xml.hasAttribute (name))
            return otherwise;
        const auto value = xml.getDoubleAttribute (name, otherwise);
        return std::isfinite (value) ? juce::jlimit (-farthest, farthest, value) : otherwise;
    }

    bool isTrue (const juce::XmlElement& xml, const char* name, bool otherwise)
    {
        return xml.hasAttribute (name) ? xml.getStringAttribute (name).trim().equalsIgnoreCase ("true") || xml.getStringAttribute (name).trim() == "1"
                                       : otherwise;
    }

    /** Every element with this tag below `xml`, itself included. */
    void forEach (const juce::XmlElement& xml, const juce::String& tag, const std::function<void (const juce::XmlElement&)>& visit, int depth = 0)
    {
        if (depth > maxDepth * 4)
            return;
        if (xml.hasTagName (tag))
            visit (xml);
        for (auto* child : xml.getChildIterator())
            forEach (*child, tag, visit, depth + 1);
    }

    std::optional<juce::Colour> colourIn (const juce::XmlElement& xml)
    {
        const auto text = xml.getStringAttribute ("color").trim();
        if (! text.startsWithChar ('#') || text.length() < 7 || ! text.substring (1, 7).containsOnly ("0123456789abcdefABCDEF"))
            return {};
        return juce::Colour (0xff000000u | (juce::uint32) text.substring (1, 7).getHexValue32());
    }

    /** Files no other thread holds the path of (JUCE writes into a shared path's memory). */
    juce::File ownCopy (const juce::File& file)
    {
        return juce::File (juce::String::fromUTF8 (file.getFullPathName().toRawUTF8()));
    }

    //==============================================================================
    /** A stretch of the song that plays a stretch of some content (a clip, or one repeat of it). */
    struct Pass
    {
        double from = 0, to = 0;    ///< in the song, seconds
        double at = 0;              ///< where in the content `from` is
        bool beats = true;          ///< the content's times are in quarter notes, else seconds
        double fadeIn = 0, fadeOut = 0;
    };

    struct AudioPiece
    {
        juce::String path;
        Pass pass;
        std::vector<std::pair<double, double>> warps;   ///< content -> second of the file
        juce::String name;
    };

    struct NotePiece
    {
        double from = 0, to = 0;
        int key = 60, velocity = 100, channel = 0;
    };

    /** What a clip plays, in the song's time. */
    struct Content
    {
        std::vector<AudioPiece> audio;
        std::vector<NotePiece> notes;
        std::map<juce::String, std::map<double, int>> controllers;  ///< lane -> second -> value
        bool hasNotes = false;                                      ///< even an empty list of them
    };

    /** A clip of the arrangement. */
    struct ClipFound
    {
        double from = 0, to = 0;
        juce::String name;
        bool on = true;
        Content content;
    };

    struct Placer
    {
        Placer (Project& p, const Package& pack)
            : project (p), package (pack), edit (p.getEdit()), tempos (edit.tempoSequence) {}

        Project& project;
        const Package& package;
        te::Edit& edit;
        const te::TempoSequence& tempos;
        double perQuarter = 1.0;        ///< the song's beats in a quarter note
        Placed placed;
        std::set<juce::String> left;
        bool wasEmpty = true;
        int passes = 0, notes = 0;

        std::map<juce::String, const juce::XmlElement*> byId;

        void leave (const char* what)                { left.insert (what); }

        //==============================================================================
        double quartersAt (double seconds) const     { return tempos.toBeats (TimePosition::fromSeconds (seconds)).inBeats() / perQuarter; }
        double secondsAt (double quarters) const     { return tempos.toTime (BeatPosition::fromBeats (quarters * perQuarter)).inSeconds(); }
        double quartersPerSecond (double seconds) const
        {
            return tempos.getBeatsPerSecondAt (TimePosition::fromSeconds (juce::jmax (0.0, seconds))) / perQuarter;
        }

        double songOf (const Pass& pass, double content) const
        {
            return pass.beats ? secondsAt (quartersAt (pass.from) + content - pass.at) : pass.from + content - pass.at;
        }

        double contentOf (const Pass& pass, double seconds) const
        {
            return pass.at + (pass.beats ? quartersAt (seconds) - quartersAt (pass.from) : seconds - pass.from);
        }

        /** The same stretch, its content counted in the unit the element says (if it says one). */
        Pass inUnitOf (Pass pass, const juce::XmlElement& xml, const char* attribute = "timeUnit") const
        {
            const auto unit = xml.getStringAttribute (attribute);
            return unit.isEmpty() ? pass : inUnit (pass, unit != "seconds");
        }

        Pass inUnit (Pass pass, bool beats) const
        {
            if (pass.beats != beats)
            {
                const auto rate = quartersPerSecond (pass.from);
                pass.at = beats ? pass.at * rate : pass.at / juce::jmax (1.0e-6, rate);
                pass.beats = beats;
            }
            return pass;
        }

        /** What a clip plays: its own content, or the timeline (or clip) it's a copy of. */
        void collectContent (const juce::XmlElement& clip, const Pass& pass, const juce::String& name, Content& into, int depth)
        {
            const auto found = byId.find (clip.getStringAttribute ("reference"));
            const auto copied = clip.hasAttribute ("reference") && found != byId.end();
            if (copied && ! found->second->hasTagName ("Clip"))
                return collect (*found->second, pass, name, into, depth);
            for (auto* child : (copied ? *found->second : clip).getChildIterator())
                collect (*child, pass, name, into, depth);
        }

        /** Where a clip plays its content: once, or once a repeat, inside what holds it. */
        std::vector<Pass> passesOf (const juce::XmlElement& clip, const Pass& in)
        {
            const auto time = num (clip, "time");
            const auto fade = [&] (const char* name)
            {
                const auto length = num (clip, name);
                const auto unit = clip.getStringAttribute ("fadeTimeUnit");
                return unit == "seconds" || (unit.isEmpty() && ! in.beats) ? length : length / juce::jmax (1.0e-6, quartersPerSecond (songOf (in, time)));
            };
            Pass whole;
            whole.from = songOf (in, time);
            whole.beats = clip.hasAttribute ("contentTimeUnit") ? clip.getStringAttribute ("contentTimeUnit") != "seconds" : in.beats;
            whole.at = num (clip, "playStart");
            whole.to = clip.hasAttribute ("duration") ? songOf (in, time + num (clip, "duration")) : in.to;

            const auto loopStart = num (clip, "loopStart"), loopEnd = num (clip, "loopEnd");
            const auto loops = clip.hasAttribute ("loopEnd") && loopEnd - loopStart > 1.0 / 256.0;
            // Without a length it's as long as the content it plays, repeats included.
            if (clip.hasAttribute ("playStop") && num (clip, "playStop") > whole.at && ! (loops && clip.hasAttribute ("duration")))
                whole.to = juce::jmin (whole.to, songOf (whole, num (clip, "playStop")));
            // A fade-in below zero is a crossfade: the clip is heard that much earlier.
            if (const auto early = -fade ("fadeInTime"); early > 0 && ! loops)
            {
                const auto from = juce::jmax (0.0, whole.from - early);
                whole.at = contentOf (whole, from);
                whole.from = from;
            }

            std::vector<Pass> all;
            for (auto part = whole; part.from < juce::jmin (whole.to, in.to) - shortest;)
            {
                if (++passes > maxPasses)
                {
                    leave ("repeats");
                    break;
                }
                part.to = loops && part.at < loopEnd ? juce::jmin (whole.to, songOf (part, loopEnd)) : whole.to;
                if (part.to <= part.from)
                    break;
                all.push_back (part);
                part.from = part.to;
                part.at = loopStart;
            }
            if (all.empty())
                return all;

            all.front().fadeIn = std::abs (fade ("fadeInTime"));
            all.back().fadeOut = juce::jmax (0.0, fade ("fadeOutTime"));

            // Only what's inside the stretch that's heard of what holds it.
            std::vector<Pass> heard;
            const auto start = juce::jmax (0.0, in.from);
            for (auto part : all)
            {
                if (part.from < start)
                {
                    if (part.to <= start)
                        continue;
                    part.at = contentOf (part, start);
                    part.from = start;
                    part.fadeIn = 0;
                }
                if (part.to > in.to)
                {
                    part.to = in.to;
                    part.fadeOut = 0;
                }
                // The fades of what holds it, where it starts and ends there.
                if (part.from - in.from < 0.001)
                    part.fadeIn = juce::jmax (part.fadeIn, in.fadeIn);
                if (in.to - part.to < 0.001)
                    part.fadeOut = juce::jmax (part.fadeOut, in.fadeOut);
                if (part.to - part.from >= shortest)
                    heard.push_back (part);
            }
            return heard;
        }

        //==============================================================================
        /** What a timeline (and what's inside it) plays during `pass`. */
        void collect (const juce::XmlElement& xml, const Pass& outer, const juce::String& name, Content& into, int depth)
        {
            if (depth > maxDepth)
                return;

            if (xml.hasTagName ("Lanes"))
            {
                const auto pass = inUnitOf (outer, xml);
                for (auto* child : xml.getChildIterator())
                    collect (*child, pass, name, into, depth + 1);
            }
            else if (xml.hasTagName ("Clips"))
            {
                const auto pass = inUnitOf (outer, xml);
                for (auto* clip : xml.getChildWithTagNameIterator ("Clip"))
                    if (isTrue (*clip, "enable", true))
                        collectClip (*clip, pass, name, into, depth + 1);
            }
            else if (xml.hasTagName ("Notes"))
                collectNotes (xml, inUnitOf (outer, xml), into);
            else if (xml.hasTagName ("Points"))
                collectControllers (xml, inUnitOf (outer, xml), into);
            else if (xml.hasTagName ("Audio"))
                addPiece (xml, outer, {}, name, into);
            else if (xml.hasTagName ("Warps"))
            {
                std::vector<std::pair<double, double>> warps;
                for (auto* w : xml.getChildWithTagNameIterator ("Warp"))
                    warps.push_back ({ num (*w, "time"), num (*w, "contentTime") });
                std::sort (warps.begin(), warps.end());

                // Quarter notes on the file's side too would need the file's own tempo.
                if (xml.getStringAttribute ("contentTimeUnit") == "beats")
                {
                    warps.clear();
                    leave ("warps");
                }
                const auto pass = inUnitOf (outer, xml);
                if (auto* audio = xml.getChildByName ("Audio"))
                    addPiece (*audio, pass, warps, name, into);
                else
                    for (auto* child : xml.getChildIterator())
                        if (! child->hasTagName ("Warp"))
                        {
                            leave ("warps");
                            collect (*child, pass, name, into, depth + 1);
                        }
            }
        }

        void collectClip (const juce::XmlElement& clip, const Pass& in, const juce::String& name, Content& into, int depth)
        {
            const auto own = clip.getStringAttribute ("name").trim();
            for (const auto& pass : passesOf (clip, in))
                collectContent (clip, pass, name.isNotEmpty() ? name : own, into, depth);
        }

        static void addPiece (const juce::XmlElement& audio, const Pass& pass, std::vector<std::pair<double, double>> warps,
                              const juce::String& name, Content& into)
        {
            if (auto* file = audio.getChildByName ("File"))
                into.audio.push_back ({ file->getStringAttribute ("path"), pass, std::move (warps), name });
        }

        void collectNotes (const juce::XmlElement& xml, const Pass& pass, Content& into)
        {
            into.hasNotes = true;
            for (auto* note : xml.getChildWithTagNameIterator ("Note"))
            {
                const auto time = num (*note, "time");
                const auto from = juce::jmax (pass.from, songOf (pass, time)), to = juce::jmin (pass.to, songOf (pass, time + num (*note, "duration")));
                const auto key = note->getIntAttribute ("key", -1);
                if (to - from < shortest || key < 0 || key > 127)
                    continue;
                if (++notes > maxNotes)
                    return leave ("repeats");
                if (note->getNumChildElements() > 0)
                    leave ("expression");
                into.notes.push_back ({ from, to, key, juce::jlimit (1, 127, juce::roundToInt (num (*note, "vel", 100.0 / 127.0) * 127.0)),
                                        note->getIntAttribute ("channel") });
            }
        }

        void collectControllers (const juce::XmlElement& xml, const Pass& pass, Content& into)
        {
            auto* target = xml.getChildByName ("Target");
            const auto expression = target != nullptr ? target->getStringAttribute ("expression") : juce::String();
            const auto bend = expression == "pitchBend";
            const auto unit = xml.getStringAttribute ("unit");
            if (! (bend || expression == "channelController") || ! (unit.isEmpty() || unit == "normalized" || unit == "linear"))
                return leave ("automation");

            const auto lane = bend ? juce::String ("pitchBend") : "cc" + juce::String (target->getIntAttribute ("controller", -1));
            if (! controllers::typeOf (lane).has_value())
                return leave ("automation");

            const auto valueOf = [&] (double value)
            {
                if (bend && unit == "linear")
                    value = 0.5 * (value + 1.0);
                return bend ? juce::jlimit (-8192, 8191, juce::roundToInt (value * 16384.0) - 8192) : juce::jlimit (0, 127, juce::roundToInt (value * 127.0));
            };

            struct Event { double time; double value; bool line; };
            std::vector<Event> events;
            for (auto* p : xml.getChildWithTagNameIterator ("RealPoint"))
                events.push_back ({ num (*p, "time"), num (*p, "value"), p->getStringAttribute ("interpolation") == "linear" });
            std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.time < b.time; });

            // The value in effect where the stretch starts, then its changes; a line goes in steps.
            auto& values = into.controllers[lane];
            const auto put = [&] (double time, double value)
            {
                if (const auto at = songOf (pass, time); at < pass.to)
                    values[juce::jmax (pass.from, at)] = valueOf (value);
            };
            for (size_t i = 0; i < events.size(); ++i)
            {
                const auto& e = events[i];
                put (e.time, e.value);
                if (! e.line || i + 1 == events.size())
                    continue;
                const auto& next = events[i + 1];
                const auto steps = juce::jmin (64, std::abs (valueOf (next.value) - valueOf (e.value)));
                for (int s = 1; s < steps; ++s)
                    put (juce::jmap ((double) s / steps, e.time, next.time), juce::jmap ((double) s / steps, e.value, next.value));
            }
        }

        //==============================================================================
        /** A track's timelines in the arrangement, and the automation, by what they belong to. */
        struct Timeline { const juce::XmlElement* xml; Pass pass; };
        std::map<juce::String, std::vector<Timeline>> timelines;
        std::vector<Timeline> curves;
        std::vector<markers::Marker> markersFound;

        void gather (const juce::XmlElement& xml, Pass pass, juce::String track, int depth)
        {
            if (depth > maxDepth)
                return;
            pass = inUnitOf (pass, xml);
            track = xml.getStringAttribute ("track", track);

            if (xml.hasTagName ("Lanes"))
                for (auto* child : xml.getChildIterator())
                    gather (*child, pass, track, depth + 1);
            else if (xml.hasTagName ("Markers"))
                addMarkers (xml, pass);
            else if (xml.hasTagName ("Points"))
                curves.push_back ({ &xml, pass });
            else if (xml.hasTagName ("Clips") || xml.hasTagName ("Notes") || xml.hasTagName ("Audio") || xml.hasTagName ("Warps"))
                timelines[track].push_back ({ &xml, pass });
        }

        void addMarkers (const juce::XmlElement& xml, const Pass& pass)
        {
            for (auto* m : xml.getChildWithTagNameIterator ("Marker"))
                markersFound.push_back ({ {}, quartersAt (songOf (pass, num (*m, "time"))) * perQuarter, m->getStringAttribute ("name"),
                                          markers::nearestTo (colourIn (*m).value_or (juce::Colours::grey)) });
        }

        std::vector<ClipFound> clipsOf (const juce::String& track)
        {
            std::vector<ClipFound> found;
            const auto keep = [&] (ClipFound clip)
            {
                if (clip.content.hasNotes || ! clip.content.audio.empty())
                    found.push_back (std::move (clip));
            };

            for (const auto& [xml, pass] : timelines[track])
            {
                if (xml->hasTagName ("Clips"))
                {
                    for (auto* clip : xml->getChildWithTagNameIterator ("Clip"))
                    {
                        ClipFound made;
                        made.name = clip->getStringAttribute ("name").trim();
                        made.on = isTrue (*clip, "enable", true);
                        const auto all = passesOf (*clip, pass);
                        if (all.empty())
                            continue;
                        made.from = all.front().from;
                        made.to = all.back().to;
                        const auto openEnded = ! clip->hasAttribute ("duration") && ! clip->hasAttribute ("playStop");
                        for (const auto& part : all)
                            collectContent (*clip, part, made.name, made.content, 0);
                        if (openEnded && ! made.content.notes.empty())
                        {
                            made.to = made.from;
                            for (const auto& n : made.content.notes)
                                made.to = juce::jmax (made.to, n.to);
                        }
                        else if (openEnded)
                            made.content.hasNotes = false; // endless and empty
                        keep (std::move (made));
                    }
                    continue;
                }

                // Notes or audio straight on the track: a clip around them.
                ClipFound made;
                collect (*xml, pass, {}, made.content, 0);
                if (made.content.notes.empty() && made.content.audio.empty())
                    continue;
                made.from = farthest;
                for (const auto& n : made.content.notes)
                {
                    made.from = juce::jmin (made.from, n.from);
                    made.to = juce::jmax (made.to, n.to);
                }
                keep (std::move (made));
            }
            return found;
        }

        //==============================================================================
        /** A control the file's automation can move: how its values are the parameter's. */
        struct Control
        {
            te::AutomatableParameter* parameter = nullptr;
            bool pan = false;
            juce::String unit;
            double min = -1.0, max = 1.0;
        };
        std::multimap<juce::String, Control> controls;

        /** A value of the file as the parameter's: a fader position, or a pan from -1 to 1. */
        static float valueOf (const Control& c, const juce::String& unit, double value)
        {
            if (c.pan)
            {
                if (unit == "linear" && c.max > c.min)
                    value = (value - c.min) / (c.max - c.min);
                else if (unit == "percent")
                    value *= 0.01;
                return (float) juce::jlimit (-1.0, 1.0, 2.0 * value - 1.0);
            }
            if (unit == "normalized")
                return (float) juce::jlimit (0.0, 1.0, value);
            const auto db = unit == "decibel" ? (float) value : te::gainToDb ((float) juce::jmax (0.0, value));
            return te::decibelsToVolumeFaderPosition (juce::jlimit (-100.0f, 6.0f, db));
        }

        /** Sets a fader or pan as the file's <Volume> or <Pan> says, and notes it for its automation. */
        void takeControl (const juce::XmlElement& channel, const char* tag, te::AutomatableParameter* parameter)
        {
            auto* xml = channel.getChildByName (tag);
            if (xml == nullptr || parameter == nullptr)
                return;
            Control c { parameter, juce::String (tag) == "Pan", xml->getStringAttribute ("unit", "linear"), num (*xml, "min", -1.0), num (*xml, "max", 1.0) };
            if (xml->hasAttribute ("value"))
                parameter->setParameter (valueOf (c, c.unit, num (*xml, "value")), juce::sendNotification);
            if (const auto id = xml->getStringAttribute ("id"); id.isNotEmpty())
                controls.emplace (id, c);
        }

        void placeCurve (const juce::XmlElement& xml, const Pass& pass)
        {
            auto* target = xml.getChildByName ("Target");
            const auto [first, last] = controls.equal_range (target != nullptr ? target->getStringAttribute ("parameter") : juce::String());
            if (first == last)
            {
                if (target == nullptr || ! ignored.count (target->getStringAttribute ("parameter")))
                    leave ("automation");
                return;
            }

            struct Point { double time, value; bool line; };
            std::vector<Point> points;
            for (auto* p : xml.getChildWithTagNameIterator ("RealPoint"))
                points.push_back ({ songOf (pass, num (*p, "time")), num (*p, "value"), p->getStringAttribute ("interpolation") == "linear" });
            std::stable_sort (points.begin(), points.end(), [] (const Point& a, const Point& b) { return a.time < b.time; });

            for (auto it = first; it != last; ++it)
            {
                const auto& c = it->second;
                const auto unit = xml.getStringAttribute ("unit", c.unit);
                juce::Array<juce::var> flat;
                const auto add = [&] (double time, float value)
                {
                    flat.add (time);
                    flat.add ((double) value);
                    flat.add (0.0);
                };
                // A straight line in the file is one of gain; a fader's is one of fader positions:
                // points in between until they're close.
                const std::function<void (double, double, double, double, int)> between = [&] (double from, double a, double to, double b, int deep)
                {
                    const auto time = 0.5 * (from + to), middle = 0.5 * (a + b);
                    const auto value = valueOf (c, unit, middle);
                    const auto off = std::abs (value - 0.5f * (valueOf (c, unit, a) + valueOf (c, unit, b)));
                    if (deep == 0 || to - from < 0.005 || off < 0.004f)
                        return;
                    between (from, a, time, middle, deep - 1);
                    add (time, value);
                    between (time, middle, to, b, deep - 1);
                };

                for (size_t i = 0; i < points.size(); ++i)
                {
                    const auto& p = points[i];
                    add (p.time, valueOf (c, unit, p.value));
                    if (i + 1 == points.size())
                        break;
                    const auto& next = points[i + 1];
                    if (p.line)
                        between (p.time, p.value, next.time, next.value, 6);
                    else if (std::abs (next.value - p.value) > 1.0e-9)
                        add (next.time, valueOf (c, unit, p.value)); // held, then a jump
                }
                if (! flat.isEmpty() && c.parameter->getCurve().getNumPoints() == 0)
                    automation::setPoints (*c.parameter, flat, &edit.getUndoManager());
            }
        }

        std::set<juce::String> ignored;     ///< the master's controls, in a song that keeps its own

        //==============================================================================
        std::map<juce::String, te::AudioTrack*> buses;      ///< by the file's channel
        struct SendFound { te::AudioTrack* from; const juce::XmlElement* xml; };
        std::vector<SendFound> sendsFound;
        std::vector<std::pair<te::Track*, juce::String>> outputsFound;     ///< tracks and folders, and the channel they play into

        void placeOutputs()
        {
            for (const auto& [track, channel] : outputsFound)
            {
                const auto to = buses.find (channel);
                if (to != buses.end() && outputs::check (*track, *to->second).isEmpty())
                    outputs::set (*track, to->second);
                else
                    leave ("routing");
            }
        }

        te::AudioTrack* newTrack (te::FolderTrack* in, te::Track*& before, const juce::String& name, const char* kind, std::optional<juce::Colour> colour)
        {
            const auto next = project.nextTrackColour();
            const auto where = in != nullptr ? te::TrackInsertPoint (in, before) : te::TrackInsertPoint::getEndOfTracks (edit);
            auto track = edit.insertNewAudioTrack (where, nullptr);
            if (track == nullptr)
                return nullptr;
            track->setName (name);
            track->setColour (colour.value_or (next));
            instruments::setKind (*track, kind);
            before = track.get();
            placed.tracks.add (track.get());
            return track.get();
        }

        void placeTracks (const juce::XmlElement& parent, te::FolderTrack* in, const juce::String& destination, int depth)
        {
            if (depth > maxDepth)
                return;
            te::Track* before = nullptr;
            for (auto* xml : parent.getChildWithTagNameIterator ("Track"))
            {
                auto* channel = xml->getChildByName ("Channel");
                const juce::XmlElement none ("Channel");
                const auto& c = channel != nullptr ? *channel : none;
                const auto role = c.getStringAttribute ("role");
                const auto id = xml->getStringAttribute ("id"), channelId = c.getStringAttribute ("id");
                const auto isFolder = xml->getChildByName ("Track") != nullptr || xml->getStringAttribute ("contentType").trim() == "tracks";

                if (role == "master" && ! isFolder && depth == 0)
                {
                    placeMaster (c);
                    continue;
                }
                if (auto* devices = c.getChildByName ("Devices"); devices != nullptr && devices->getNumChildElements() > 0)
                    leave ("plugins");
                const auto to = c.getStringAttribute ("destination");
                const auto elsewhere = to.isNotEmpty() && destination.isNotEmpty() && to != destination;

                const auto name = xml->getStringAttribute ("name").trim();
                if (isFolder)
                {
                    const auto next = project.nextTrackColour();
                    const auto where = in != nullptr ? te::TrackInsertPoint (in, before) : te::TrackInsertPoint::getEndOfTracks (edit);
                    auto* folder = folders::create (edit, name.isNotEmpty() ? name : folders::nextName (edit), colourIn (*xml).value_or (next), where);
                    if (folder == nullptr)
                        continue;
                    before = folder;
                    placed.tracks.add (folder);
                    const auto vca = role == "vca";
                    folders::setVca (*folder, vca, &edit.getUndoManager());
                    if (elsewhere && vca)
                        leave ("routing");
                    else if (elsewhere)
                        outputsFound.push_back ({ folder, to });
                    if (! vca)
                        if (auto* fader = folders::volumeOf (*folder))
                            takeControl (c, "Pan", fader->panParam.get());
                    takeControl (c, "Volume", folders::faderOf (*folder));
                    takeSwitches (c, *folder);
                    if (c.getChildByName ("Sends") != nullptr && c.getChildByName ("Sends")->getNumChildElements() > 0)
                        leave ("sends");
                    if (! timelines[id].empty())
                        leave ("folderClips");
                    placeTracks (*xml, folder, vca ? destination : channelId, depth + 1);
                    continue;
                }

                const auto clips = clipsOf (id);
                auto hasNotes = false, hasAudio = false, hasDrums = false;
                for (const auto& clip : clips)
                {
                    hasNotes = hasNotes || clip.content.hasNotes;
                    hasAudio = hasAudio || ! clip.content.audio.empty();
                    for (const auto& n : clip.content.notes)
                        hasDrums = hasDrums || n.channel == 9;
                }

                const auto playInto = [&] (te::AudioTrack& track)
                {
                    if (elsewhere)
                        outputsFound.push_back ({ &track, to });
                };

                if (role == "effect" && ! hasNotes && ! hasAudio)
                {
                    const auto number = sends::nextFreeBus (edit);
                    if (number < 0)
                        leave ("buses");
                    // A bus stays outside folders: it gathers what's sent to it already.
                    auto* outside = before;
                    if (auto* bus = newTrack (number < 0 ? in : nullptr, number < 0 || in == nullptr ? before : outside, name.isNotEmpty() ? name : juce::String ("Bus"), "audio", colourIn (*xml)))
                    {
                        if (number >= 0)
                        {
                            sends::makeBus (*bus, number);
                            buses[channelId] = bus;
                        }
                        takeChannel (c, *bus);
                        playInto (*bus);
                    }
                    continue;
                }

                // A track with both notes and audio becomes two, one for each.
                const auto contents = xml->getStringAttribute ("contentType");
                const auto notesOnly = contents.contains ("notes") && ! contents.contains ("audio");
                if (hasNotes || (! hasAudio && notesOnly))
                    if (auto* track = newTrack (in, before, name.isNotEmpty() ? name : juce::String ("Instrument"), "instrument", colourIn (*xml)))
                    {
                        const auto words = juce::StringArray::fromTokens (name.toLowerCase(), " -_.,()", {});
                        hasDrums = hasDrums || words.contains ("drums") || words.contains ("drum") || words.contains ("percussion");
                        if (auto plugin = instruments::create (edit, hasDrums ? "drums" : "keys"))
                            instruments::appendUserPlugin (*track, plugin);
                        leave ("instruments");
                        takeChannel (c, *track);
                        playInto (*track);
                        for (const auto& clip : clips)
                            if (clip.content.hasNotes)
                                placeNotes (*track, clip);
                    }
                if (hasAudio || (! hasNotes && ! notesOnly))
                    if (auto* track = newTrack (in, before, name.isNotEmpty() ? name : juce::String ("Audio"), "audio", colourIn (*xml)))
                    {
                        takeChannel (c, *track);
                        playInto (*track);
                        for (const auto& clip : clips)
                            for (const auto& piece : clip.content.audio)
                                placeAudio (*track, piece, clip.on);
                    }
            }
        }

        void takeSwitches (const juce::XmlElement& channel, te::Track& track)
        {
            if (auto* mute = channel.getChildByName ("Mute"))
                track.setMute (isTrue (*mute, "value", false));
            if (isTrue (channel, "solo", false))
                track.setSolo (true);
        }

        void takeChannel (const juce::XmlElement& channel, te::AudioTrack& track)
        {
            if (auto* fader = track.getVolumePlugin())
            {
                takeControl (channel, "Pan", fader->panParam.get());
                takeControl (channel, "Volume", fader->volParam.get());
            }
            takeSwitches (channel, track);
            if (auto* all = channel.getChildByName ("Sends"))
                for (auto* send : all->getChildWithTagNameIterator ("Send"))
                    sendsFound.push_back ({ &track, send });
        }

        void placeMaster (const juce::XmlElement& channel)
        {
            if (auto* devices = channel.getChildByName ("Devices"); devices != nullptr && devices->getNumChildElements() > 0)
                leave ("plugins");
            auto fader = edit.getMasterVolumePlugin();
            if (wasEmpty && fader != nullptr)
            {
                takeControl (channel, "Pan", fader->panParam.get());
                takeControl (channel, "Volume", fader->volParam.get());
                return;
            }
            for (const auto* tag : { "Pan", "Volume" })
                if (auto* xml = channel.getChildByName (tag))
                    ignored.insert (xml->getStringAttribute ("id"));
        }

        void placeSends()
        {
            for (const auto& [from, xml] : sendsFound)
            {
                const auto to = buses.find (xml->getStringAttribute ("destination"));
                if (to == buses.end() || sends::isBus (*from) || sends::findSend (*from, sends::busNumberOf (*to->second)) != nullptr)
                {
                    leave ("sends");
                    continue;
                }
                if (auto* send = sends::addSend (*from, sends::busNumberOf (*to->second), 0.0f))
                {
                    channel::setPreFader (*send, xml->getStringAttribute ("type") == "pre", &edit.getUndoManager());
                    takeControl (*xml, "Volume", send->gain.get());
                }
            }
        }

        //==============================================================================
        void placeNotes (te::AudioTrack& track, const ClipFound& found)
        {
            auto clip = track.insertMIDIClip (found.name.isNotEmpty() ? found.name : track.getName(),
                                              { TimePosition::fromSeconds (found.from), TimePosition::fromSeconds (found.to) }, nullptr);
            if (clip == nullptr)
                return;
            clip->setMuted (! found.on);

            const auto beatAt = [&] (double seconds) { return tempos.toBeats (TimePosition::fromSeconds (seconds)).inBeats(); };
            const auto start = beatAt (found.from);
            for (const auto& n : found.content.notes)
            {
                const auto from = beatAt (n.from);
                clip->getSequence().addNote (n.key, BeatPosition::fromBeats (juce::jmax (0.0, from - start)), BeatDuration::fromBeats (beatAt (n.to) - from),
                                             n.velocity, 0, nullptr);
            }

            for (const auto& [lane, events] : found.content.controllers)
            {
                // A lane holds controllers::maxEvents: a denser one is thinned evenly.
                const auto every = events.size() / (size_t) controllers::maxEvents + 1;
                juce::Array<juce::var> flat;
                size_t i = 0;
                for (const auto& [time, value] : events)
                    if (i++ % every == 0)
                    {
                        flat.add (juce::jmax (0.0, beatAt (time) - start));
                        flat.add (value);
                    }
                controllers::setLane (*clip, lane, flat, nullptr);
            }
        }

        /** The file's audio as a clip: as recorded, at a speed of its own, or following the tempo
            (with warp markers where its beats aren't evenly spaced). */
        void placeAudio (te::AudioTrack& track, const AudioPiece& piece, bool on)
        {
            const auto found = package.audio.find (piece.path);
            if (found == package.audio.end() || found->second.error.isNotEmpty() || found->second.seconds <= 0)
                return; // said once for each file (place)
            const auto& source = found->second.source;
            const auto length = found->second.seconds;

            auto pass = piece.pass;
            auto warps = piece.warps;
            warps.erase (std::unique (warps.begin(), warps.end(), [] (const auto& a, const auto& b)
                                      { return b.first - a.first < 1.0e-6 || b.second - a.second < 1.0e-6; }), warps.end());

            // Where a second of the file plays in the content, on past the first and last warp.
            const auto contentAt = [&warps] (double second)
            {
                size_t i = 1;
                while (i + 1 < warps.size() && warps[i].second < second)
                    ++i;
                const auto &a = warps[i - 1], &b = warps[i];
                return a.first + (second - a.second) * (b.first - a.first) / (b.second - a.second);
            };

            auto speed = 1.0;
            std::optional<double> bpm;
            std::vector<warp::Marker> pins;
            if (warps.size() < 2)
                pass = inUnit (pass, false);
            else
            {
                const auto rate = quartersPerSecond (pass.from);
                const auto steady = [&]
                {
                    const auto straight = (warps.back().first - warps.front().first) / (warps.back().second - warps.front().second);
                    for (const auto& w : warps)
                        if (std::abs (warps.front().first + (w.second - warps.front().second) * straight - w.first) > 0.0005 * (pass.beats ? rate : 1.0))
                            return false;
                    return true;
                }();

                // Unevenly stretched, in seconds: the same in the song's beats where it starts.
                if (! pass.beats && ! steady)
                {
                    for (auto& w : warps)
                        w.first *= rate;
                    pass = inUnit (pass, true);
                }

                const auto start = contentAt (0.0), end = contentAt (length);
                pass.at -= start;
                if (! pass.beats)
                    speed = length / (end - start);
                else if (const auto own = (end - start) / length * 60.0; own >= cliptempo::minBpm && own <= cliptempo::maxBpm)
                {
                    bpm = own;
                    if (! steady)
                        for (const auto& w : warps)
                            if (w.second > warp::minGap && w.second < length - warp::minGap)
                                pins.push_back ({ w.second, (w.first - start) * 60.0 / own });
                }
                else
                {
                    // Slower or faster than a clip's own tempo can be: at the speed it has here.
                    speed = rate * 60.0 / own;
                    pass.at /= rate;
                    pass.beats = false;
                    if (! steady || tempos.getNumTempos() > 1)
                        leave ("warps");
                }

                if (speed < clipstretch::minSpeed || speed > clipstretch::maxSpeed)
                {
                    pass.at *= speed;
                    speed = 1.0;
                    leave ("warps");
                }
            }

            // Only where the file has sound.
            const auto fileEnd = songOf (pass, bpm.has_value() ? length * *bpm / 60.0 : length / speed);
            if (pass.at < 0)
            {
                const auto from = songOf (pass, 0.0);
                pass.from = from;
                pass.at = 0;
                pass.fadeIn = 0;
            }
            if (fileEnd < pass.to)
                pass.to = fileEnd;
            if (pass.to - pass.from < shortest)
                return;

            const tracktion::TimeRange range (TimePosition::fromSeconds (pass.from), TimePosition::fromSeconds (pass.to));
            auto clip = track.insertWaveClip (piece.name.isNotEmpty() ? piece.name : source.getFileNameWithoutExtension(), source, { range, {} }, false);
            if (clip == nullptr)
                return;
            playAsRecorded (*clip, range);
            // As Project::placeImport: absolute in memory, relative in project.json.
            clip->getSourceFileReference().setToFile (source, te::SourceFileReference::PathStyle::alwaysAbsolute, false);

            auto offset = pass.at;
            if (bpm.has_value())
            {
                offset = pass.at / quartersPerSecond (pass.from);
                if (cliptempo::setFollows (*clip, true, bpm).isNotEmpty() || warp::restore (*clip, pins) > 0)
                    leave ("warps");
            }
            else if (std::abs (speed - 1.0) > 1.0e-6 && clipstretch::setSpeed (*clip, speed).isNotEmpty())
                leave ("warps");
            clip->setPosition ({ range, TimeDuration::fromSeconds (offset) });

            if (pass.fadeIn > 0)
                clip->setFadeIn (TimeDuration::fromSeconds (pass.fadeIn));
            if (pass.fadeOut > 0)
                clip->setFadeOut (TimeDuration::fromSeconds (pass.fadeOut));
            clip->setMuted (! on);
        }

        //==============================================================================
        /** The file's tempo and time signatures, for a song without clips. */
        void takeTempo (const juce::XmlElement& root)
        {
            auto* transport = root.getChildByName ("Transport");
            auto* arrangement = root.getChildByName ("Arrangement");
            const auto childOf = [] (const juce::XmlElement* xml, const char* tag) { return xml != nullptr ? xml->getChildByName (tag) : nullptr; };

            auto numerator = 4, denominator = 4;
            if (auto* meter = childOf (transport, "TimeSignature"))
            {
                numerator = meter->getIntAttribute ("numerator", 4);
                denominator = meter->getIntAttribute ("denominator", 4);
            }
            auto* changes = childOf (arrangement, "TimeSignatureAutomation");
            if (changes != nullptr)
                if (auto* first = changes->getChildByName ("TimeSignaturePoint"); first != nullptr && num (*first, "time") <= 0)
                {
                    numerator = first->getIntAttribute ("numerator", numerator);
                    denominator = first->getIntAttribute ("denominator", denominator);
                }
            if (numerator < 1 || numerator > tempo::maxNumerator || ! tempo::isDenominator (denominator))
            {
                leave ("meters");
                numerator = denominator = 4;
            }

            const auto beats = denominator / 4.0;
            std::vector<tempo::Meter> meters { { 0.0, numerator } };
            if (changes != nullptr)
                for (auto* p : changes->getChildWithTagNameIterator ("TimeSignaturePoint"))
                    if (num (*p, "time") > 0)
                    {
                        // One beat note for the whole song (daw/Tempo.h).
                        if (p->getIntAttribute ("denominator", denominator) != denominator)
                            leave ("meters");
                        else
                            meters.push_back ({ num (*p, "time") * beats, p->getIntAttribute ("numerator", numerator) });
                    }
            const auto wanted = meters.size();
            tempo::setMeters (edit, std::move (meters), denominator);
            if (tempo::metersOf (edit).size() < wanted)
                leave ("meters");

            const auto bpmIn = [] (const juce::XmlElement& xml) { return juce::jlimit (tempo::minBpm, tempo::maxBpm, num (xml, "value", 120.0)); };
            std::vector<tempo::Change> list;
            if (auto* xml = childOf (transport, "Tempo"))
                list.push_back ({ 0.0, bpmIn (*xml) });
            if (auto* curve = childOf (arrangement, "TempoAutomation"))
                for (auto* p : curve->getChildWithTagNameIterator ("RealPoint"))
                {
                    const auto beat = juce::jmax (0.0, num (*p, "time")) * beats;
                    if (beat <= 0)
                        list.clear();
                    tempo::Change change { beat, bpmIn (*p) };
                    change.ramp = p->getStringAttribute ("interpolation") == "linear";
                    list.push_back (change);
                }
            tempo::setChanges (edit, std::move (list));
        }

        void run()
        {
            const auto& root = *package.project;
            for (auto* t : te::getAudioTracks (edit))
                wasEmpty = wasEmpty && t->getClips().isEmpty();
            if (wasEmpty)
                takeTempo (root);
            else
                leave ("kept");
            perQuarter = tempo::denominatorOf (edit) / 4.0;

            for (const auto* tag : { "Clip", "Clips", "Lanes", "Notes", "Points", "Audio", "Warps" })
                forEach (root, tag, [this] (const juce::XmlElement& timeline)
                {
                    if (const auto id = timeline.getStringAttribute ("id"); id.isNotEmpty())
                        byId.emplace (id, &timeline);
                });

            const Pass all { 0.0, secondsAt (farthest), 0.0, true };
            if (auto* arrangement = root.getChildByName ("Arrangement"))
                for (auto* child : arrangement->getChildIterator())
                    if (child->hasTagName ("Lanes") || child->hasTagName ("Markers"))
                        gather (*child, all, {}, 0);

            // A session view's clips aren't part of the song's timeline.
            if (auto* scenes = root.getChildByName ("Scenes"))
                forEach (*scenes, "Clip", [this] (const juce::XmlElement&) { leave ("scenes"); });

            auto* structure = root.getChildByName ("Structure");
            if (structure == nullptr)
                return;
            juce::String master;
            forEach (*structure, "Channel", [&] (const juce::XmlElement& c)
            {
                if (master.isEmpty() && c.getStringAttribute ("role") == "master")
                    master = c.getStringAttribute ("id");
            });
            placeTracks (*structure, nullptr, master, 0);
            placeSends();
            placeOutputs();
            for (const auto& [xml, pass] : curves)
                placeCurve (*xml, pass);
            if (wasEmpty && ! markersFound.empty())
                markers::setAll (edit, markersFound, &edit.getUndoManager());

            for (const auto& [path, item] : package.audio)
                if (item.error.isNotEmpty())
                    placed.warnings.addIfNotAlreadyThere (item.error);
            say();
        }

        void say()
        {
            const auto add = [this] (const char* what, const char* text)
            {
                if (left.count (what) > 0)
                    placed.warnings.add (text);
            };
            add ("kept", "The song keeps its own tempo, time signature, markers and master; the new tracks follow its bars and beats.");
            add ("instruments", "Tracks with notes play a built-in instrument for now: choose their sounds again.");
            add ("plugins", "Plugins and their settings didn't come along: add the effects again.");
            add ("automation", "Only volume, pan and send automation came along.");
            add ("routing", "Some tracks played into a track that isn't a bus here: they play into their folder or the master.");
            add ("sends", "Sends to anything but an effect track were left out.");
            add ("buses", "The song can't hold that many buses: some effect tracks came in as audio tracks.");
            add ("folderClips", "Clips on a folder itself were left out.");
            add ("warps", "Some audio is stretched in a way that couldn't be kept exactly: check its timing.");
            add ("meters", "Time signatures with another beat note, or off a bar line, were left out.");
            add ("expression", "Bends and other changes inside single notes were left out.");
            add ("scenes", "Clips outside the arrangement (a clip launcher's) were left out.");
            add ("repeats", "A clip repeats too many times: only its first repeats came along.");
        }
    };
}

bool isFile (const juce::File& file)
{
    return file.hasFileExtension ("dawproject");
}

void Package::discard() const
{
    for (const auto& file : made)
        file.deleteFile();
}

Package open (const juce::File& file, const juce::File& audioFolder, const juce::File& bundle,
              juce::AudioFormatManager& formats, juce::String& error, const std::function<bool()>& stop)
{
    Package package;
    const auto refuse = [&]
    {
        error = file.getFileName() + " isn't a DAWproject file that can be read.";
        return Package {};
    };

    juce::ZipFile zip (file);
    const auto entry = zip.getIndexOfFileName ("project.xml");
    if (entry < 0 || zip.getEntry (entry)->uncompressedSize > maxXmlBytes)
        return refuse();
    if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (entry)); in != nullptr)
        package.project = juce::parseXML (in->readEntireStreamAsString());
    if (package.project == nullptr || ! package.project->hasTagName ("Project"))
        return refuse();

    // Every file a clip plays, once.
    std::vector<std::pair<juce::String, bool>> wanted;
    forEach (*package.project, "Audio", [&] (const juce::XmlElement& audio)
    {
        if (auto* f = audio.getChildByName ("File"))
            if (const auto path = f->getStringAttribute ("path"); path.isNotEmpty() && package.audio.count (path) == 0)
            {
                package.audio[path] = {};
                wanted.push_back ({ path, isTrue (*f, "external", false) });
            }
    });

    for (const auto& [path, external] : wanted)
    {
        auto& item = package.audio[path];
        const auto name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        item.error = name + " isn't in the DAWproject file, so its clips were left out.";
        juce::File source;

        if (external)
        {
            // Beside the file, or on this computer. Never on another one: a song that names a network
            // path would make Windows sign in there.
            const auto network = path.startsWith ("\\\\") || path.startsWith ("//");
            if (! network && ! path.containsIgnoreCase ("://"))
                source = juce::File::isAbsolutePath (path) ? juce::File (path) : file.getParentDirectory().getChildFile (path);
            if (source == juce::File() || ! source.existsAsFile())
                continue;
        }
        else
        {
            const auto index = zip.getIndexOfFileName (path);
            std::unique_ptr<juce::InputStream> in (index >= 0 ? zip.createStreamForEntry (index) : nullptr);
            if (in == nullptr)
                continue;

            // Under a name of our own: one in a ZIP can point out of the folder.
            const auto legal = juce::File::createLegalFileName (name);
            const auto dot = legal.lastIndexOfChar ('.');
            auto stem = (dot > 0 ? legal.substring (0, dot) : legal).trim().substring (0, 100);
            if (stem.isEmpty())
                stem = "Audio";
            source = audioFolder.getNonexistentChildFile (stem, dot > 0 ? legal.substring (dot) : juce::String (".wav"), false);

            auto failed = false;
            {
                juce::FileOutputStream out (source);
                juce::HeapBlock<char> block (1 << 16);
                failed = out.failedToOpen();
                while (! failed)
                {
                    if (stop != nullptr && stop())
                    {
                        failed = true;
                        break;
                    }
                    const auto read = in->read (block, 1 << 16);
                    if (read <= 0)
                        break;
                    failed = ! out.write (block, (size_t) read);
                }
                out.flush();
                failed = failed || out.getStatus().failed();
            }
            if (failed)
            {
                source.deleteFile();
                if (stop != nullptr && stop())
                {
                    package.discard();
                    error = "Stopped.";
                    return {};
                }
                item.error = "Couldn't copy " + name + " into the song.";
                continue;
            }
        }

        item = Project::prepareImport ({ ownCopy (source) }, audioFolder, bundle, formats).front();
        if (! external && (item.error.isNotEmpty() || item.source != item.original))
            source.deleteFile(); // not audio, or a mended copy took its place
        if (item.error.isEmpty() && (! external || item.source != item.original))
            package.made.push_back (item.source);
    }
    return package;
}

Placed place (Project& project, const Package& package)
{
    Placer placer (project, package);
    if (package.project != nullptr)
        placer.run();
    return placer.placed;
}

} // namespace label::dawproject
