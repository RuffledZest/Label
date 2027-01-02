#include "daw/ProjectFormat.h"
#include "daw/Automation.h"
#include "daw/Channel.h"
#include "daw/ClipEdits.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Controllers.h"
#include "daw/Folders.h"
#include "daw/Freeze.h"
#include "daw/KeptSound.h"
#include "dsp/PlayedLevel.h"
#include "dsp/DrumSampler.h"
#include "dsp/Sampler.h"
#include "daw/Ripple.h"
#include "daw/SongEnd.h"
#include "daw/SongKey.h"
#include "daw/SongNotes.h"
#include "daw/MidiControl.h"
#include "daw/Instruments.h"
#include "daw/PitchEdits.h"
#include "daw/PlainAudio.h"
#include "daw/Outputs.h"
#include "daw/Sends.h"
#include "daw/Sidechain.h"
#include "daw/Takes.h"
#include "daw/Tempo.h"
#include "daw/WarpMarkers.h"
#include "daw/Markers.h"
#include "daw/MidiTakes.h"
#include "daw/Vocals.h"

namespace label::format
{

using namespace tracktion::literals;

namespace
{
    juce::var object()                              { return juce::var (new juce::DynamicObject()); }
    void set (juce::var& o, const char* key, juce::var value) { o.getDynamicObject()->setProperty (key, std::move (value)); }

    double number (const juce::var& o, const char* key, double fallback)
    {
        const auto& v = o[key];
        return (v.isDouble() || v.isInt() || v.isInt64()) ? (double) v : fallback;
    }

    bool flag (const juce::var& o, const char* key, bool fallback)
    {
        const auto& v = o[key];
        return v.isBool() ? (bool) v : fallback;
    }

    juce::String sourcePathFor (const juce::File& file, const juce::File& bundleDir)
    {
        if (file.isAChildOf (bundleDir))
            return file.getRelativePathFrom (bundleDir).replaceCharacter ('\\', '/');

        return file.getFullPathName();
    }

    juce::File resolveSource (const juce::String& path, const juce::File& bundleDir)
    {
        return juce::File::isAbsolutePath (path) ? juce::File (path) : bundleDir.getChildFile (path);
    }

    void writeLoop (juce::var& c, const te::Clip& clip)
    {
        if (const auto loop = cliploop::loopOf (clip))
        {
            auto o = object();
            set (o, "start", loop->start);
            set (o, "length", loop->length);
            set (o, "phase", loop->phase);
            set (c, "loop", o);
        }
    }

    void readLoop (const juce::var& c, te::Clip& clip)
    {
        if (c["loop"].isObject())
            cliploop::restore (clip, { number (c["loop"], "start", 0.0), number (c["loop"], "length", 0.0), number (c["loop"], "phase", 0.0) });
    }

    juce::var writeAudioClip (te::WaveAudioClip& clip, const juce::File& bundleDir)
    {
        const auto position = clip.getPosition();

        auto c = object();
        set (c, "kind", "audio");
        set (c, "name", clip.getName());
        // Its own recording (with pitch edits it plays a corrected copy, made again from these).
        set (c, "source", sourcePathFor (pitchedits::originalOf (clip), bundleDir));
        set (c, "start", position.getStart().inSeconds());
        set (c, "length", position.getLength().inSeconds());
        set (c, "offset", position.getOffset().inSeconds());
        set (c, "gainDb", clip.getGainDB());
        if (clip.isMuted()) set (c, "mute", true);
        writeLoop (c, clip);

        // Only what differs from the defaults, so plain clips stay short.
        const auto fades = clipedits::fadesOf (clip);
        if (fades.in > 0)  set (c, "fadeIn", fades.in);
        if (fades.out > 0) set (c, "fadeOut", fades.out);
        if (fades.inCurve != te::AudioFadeCurve::linear)  set (c, "fadeInCurve", clipedits::nameOf (fades.inCurve));
        if (fades.outCurve != te::AudioFadeCurve::linear) set (c, "fadeOutCurve", clipedits::nameOf (fades.outCurve));
        if (clip.getIsReversed()) set (c, "reversed", true);
        if (cliptempo::follows (clip))
        {
            set (c, "followTempo", true);
            set (c, "bpm", cliptempo::bpmOf (clip));
        }
        if (const auto speed = clipstretch::speedOf (clip); std::abs (speed - 1.0) > 1.0e-9) set (c, "speed", speed);
        if (const auto pitch = clipstretch::pitchOf (clip); pitch != 0.0) set (c, "pitch", pitch);
        if (clipstretch::qualityOf (clip) != clipstretch::Quality::best) set (c, "stretchQuality", clipstretch::nameOf (clipstretch::qualityOf (clip)));
        if (const auto markers = warp::savedOf (clip); ! markers.empty())
        {
            // Warp markers (daw/WarpMarkers): [source, at] pairs in seconds, in order.
            juce::Array<juce::var> list;
            for (const auto& marker : markers)
                list.add (juce::Array<juce::var> { marker.source, marker.at });
            set (c, "warp", list);
        }
        if (const auto edits = pitchedits::editsOf (clip); ! edits.empty())
        {
            // Pitch edits (daw/PitchEdits): [start, end, semitones] in seconds of the recording,
            // and the drift flattened (0-1) as a fourth value when there is some.
            juce::Array<juce::var> list;
            for (const auto& e : edits)
                list.add (e.drift > 0.0 ? juce::Array<juce::var> { e.start, e.end, e.semitones, e.drift }
                                        : juce::Array<juce::var> { e.start, e.end, e.semitones });
            set (c, "pitchEdits", list);
        }
        return c;
    }

    juce::var writeMidiClip (te::MidiClip& clip)
    {
        const auto position = clip.getPosition();

        auto c = object();
        set (c, "kind", "midi");
        set (c, "name", clip.getName());
        set (c, "start", position.getStart().inSeconds());
        set (c, "length", position.getLength().inSeconds());
        set (c, "offset", position.getOffset().inSeconds());
        if (clip.isMuted()) set (c, "mute", true);
        writeLoop (c, clip);

        // Notes are in beats from the clip start, so they follow tempo changes.
        juce::Array<juce::var> notes;
        for (auto* note : clip.getSequence().getNotes())
        {
            auto n = object();
            set (n, "pitch", note->getNoteNumber());
            set (n, "start", note->getStartBeat().inBeats());
            set (n, "length", note->getLengthBeats().inBeats());
            set (n, "velocity", note->getVelocity());

            if (const auto lyric = note->state.getProperty ("lyric").toString(); lyric.isNotEmpty())
                set (n, "lyric", lyric);

            // Vocal expression: only what the user set (absent = automatic).
            const auto e = vocals::expressionOf (*note);
            const std::pair<const char*, float> fields[] { { "vibratoDepth", e.vibratoDepth }, { "vibratoRate", e.vibratoRate },
                                                           { "vibratoDelay", e.vibratoDelay }, { "glide", e.glide } };
            for (const auto& [name, value] : fields)
                if (value >= 0)
                    set (n, name, value);

            // Sounds picked or retimed in the Vocal Editor (absent = automatic).
            vocal::writeSoundEdits (vocals::soundEditsOf (*note), *n.getDynamicObject());

            notes.add (n);
        }

        set (c, "notes", notes);

        // Controller lanes (CCs, pitch bend), only when the clip has any.
        if (const auto lanes = controllers::toJson (clip); ! lanes.isVoid())
            set (c, "controllers", lanes);

        // Takes (loop-recorded passes): every take, and which one plays. "notes" and "controllers"
        // above are the playing take's.
        if (const auto takes = miditakes::toJson (clip); ! takes.isVoid())
        {
            set (c, "takes", takes["takes"]);
            set (c, "take", takes["take"]);
        }

        // Vocal Editor curves, as flat [beat, value, beat, value, ...] arrays.
        auto curves = object();
        bool anyCurve = false;

        for (int p = 0; p < (int) vocal::Param::count; ++p)
        {
            const auto curve = vocals::curveOf (clip, (vocal::Param) p);

            if (curve.empty())
                continue;

            juce::Array<juce::var> flat;
            for (const auto& [beat, value] : curve)
            {
                flat.add (beat);
                flat.add (value);
            }

            set (curves, vocals::nameOf ((vocal::Param) p), flat);
            anyCurve = true;
        }

        if (anyCurve)
            set (c, "curves", curves);

        // A vocal clip's own voice (absent: the track's), kept as written like the track's.
        if (const auto voice = vocals::voicePathOf (clip); voice.isNotEmpty())
            set (c, "voice", voice);
        if (const auto speaker = vocals::speakerOf (clip); speaker.isNotEmpty())
            set (c, "speaker", speaker);

        return c;
    }

    // What the song says about a placeholder's parameters, kept on it (as JSON text) so that saving
    // the song here loses nothing for when the plugin is back.
    const juce::Identifier keptLanes ("labelKeptLanes"), keptControls ("labelKeptControls");

    /** A plugin as { type, name, enabled, state }. "state" is the plugin's own settings
        (Tracktion's XML for it, which wraps a VST3's data): opaque by design. */
    juce::var writePlugin (te::Plugin& plugin)
    {
        // 4OSC's own flush rewrites its modulation matrix (unused by Label) through the undo
        // manager every time, which left a nameless step on the undo stack after each save and
        // autosave (so Ctrl+Z seemed to do nothing, and redo history was lost). Its parameters
        // are saved by the base class flush, which only records actual changes.
        // An automated third-party plugin in a helper saves its settled settings instead
        // (automation::stableStateOf): asking for its live ones would store wherever playback
        // left its automated parameters, through the undo manager, at every save and autosave.
        if (dynamic_cast<te::FourOscPlugin*> (&plugin) != nullptr)
            plugin.te::Plugin::flushPluginStateToValueTree();
        else if (! automation::savesSettledState (plugin))
            plugin.flushPluginStateToValueTree();

        auto p = object();
        set (p, "type", plugin.getPluginType());
        set (p, "name", plugin.getName());
        set (p, "enabled", plugin.isEnabled());
        // Automated parameters save the value the user set, not wherever playback left them.
        // Without the freeze mark: the track's "freeze" says what is frozen (read applies it).
        auto state = automation::stableStateOf (plugin);
        state.removeProperty (freeze::pluginMark, nullptr);
        state.removeProperty (keptLanes, nullptr); // written with the song's own (addKept)
        state.removeProperty (keptControls, nullptr);
        set (p, "state", state.toXmlString (juce::XmlElement::TextFormat().singleLine()));
        return p;
    }

    /** A third-party plugin this computer doesn't have (or that wouldn't start): a silent
        placeholder that keeps the plugin's settings (Tracktion's), but has no parameters. */
    bool isPlaceholder (te::Plugin& plugin)
    {
        auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin);
        return external != nullptr && external->getAudioPluginInstance() == nullptr;
    }

    juce::String notHere (const juce::String& plugin, const juce::String& where)
    {
        return plugin + " isn't available, so " + where + " plays without it. Its settings are kept.";
    }

    /** Keeps an entry whose parameter isn't there, if its plugin is a placeholder. */
    void keepForLater (const juce::var& entry, const std::vector<te::Plugin*>& plugins, const juce::Identifier& where)
    {
        const auto index = (int) number (entry, "plugin", -1.0);
        if (entry["target"].toString() != "plugin" || index < 0 || index >= (int) plugins.size())
            return;

        if (auto* plugin = plugins[(size_t) index]; plugin != nullptr && isPlaceholder (*plugin))
        {
            auto kept = juce::JSON::parse (plugin->state[where].toString());
            if (! kept.isArray())
                kept = juce::Array<juce::var>();
            kept.append (entry);
            plugin->state.setProperty (where, juce::JSON::toString (kept, true), nullptr);
        }
    }

    /** Adds what keepForLater kept to the entries being saved. */
    void addKept (juce::Array<juce::var>& entries, const juce::Array<te::Plugin*>& plugins, const juce::Identifier& where)
    {
        for (int i = 0; i < plugins.size(); ++i)
            if (isPlaceholder (*plugins[i]))
                if (const auto kept = juce::JSON::parse (plugins[i]->state[where].toString()); kept.isArray())
                    for (const auto& entry : *kept.getArray())
                    {
                        entry.getDynamicObject()->setProperty ("plugin", i); // it may have moved
                        entries.add (entry);
                    }
    }

    /** Says which parameter an entry is about, by what it belongs to (see writeLanes). */
    void nameParameter (juce::var& lane, te::AutomatableParameter& p, const juce::Array<te::Plugin*>& plugins)
    {
        auto* plugin = p.getPlugin();

        if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (plugin))
        {
            set (lane, "target", &p == vp->panParam.get() ? "pan" : "volume");
        }
        else if (dynamic_cast<te::VCAPlugin*> (plugin) != nullptr) // a VCA folder's fader
        {
            set (lane, "target", "volume");
        }
        else if (dynamic_cast<ChannelInputPlugin*> (plugin) != nullptr)
        {
            set (lane, "target", "trim");
        }
        else if (auto* send = dynamic_cast<te::AuxSendPlugin*> (plugin))
        {
            set (lane, "target", "send");
            set (lane, "bus", send->getBusNumber());
        }
        else
        {
            set (lane, "target", "plugin");
            set (lane, "plugin", plugins.indexOf (plugin));
            set (lane, "param", automation::savedIdOf (p));
        }
    }

    /** What MIDI controllers move among these parameters: [{ target..., channel, controller }]. */
    void writeControls (juce::var& owner, te::Edit& edit, const juce::Array<te::AutomatableParameter*>& params, const juce::Array<te::Plugin*>& plugins)
    {
        juce::Array<juce::var> controls;
        for (const auto& link : midicontrol::linksOf (edit))
            if (auto* p = automation::find (edit, link.key); p != nullptr && params.contains (p))
            {
                auto control = object();
                nameParameter (control, *p, plugins);
                set (control, "channel", link.channel);
                set (control, "controller", link.controller);
                controls.add (control);
            }

        addKept (controls, plugins, keptControls);

        if (! controls.isEmpty())
            set (owner, "midiControls", controls);
    }

    /** Lanes as saved: [{ target, bus | plugin + param, shown, points }]. Lanes name their parameter
        by what it belongs to (plugin ids change every time a song opens): target "volume", "pan",
        "send" (with its bus) or "plugin" (an index into the owner's "plugins", and the
        parameter's id). Open lanes first, then the other automated parameters. */
    juce::Array<juce::var> writeLanes (te::Edit& edit, const juce::Array<te::AutomatableParameter*>& params,
                                       const juce::StringArray& shown, const juce::Array<te::Plugin*>& plugins)
    {
        juce::Array<te::AutomatableParameter*> lanes;

        for (const auto& key : shown)
            if (auto* p = automation::find (edit, key); p != nullptr && params.contains (p))
                lanes.addIfNotAlreadyThere (p);

        for (auto* p : params)
            if (automation::isAutomated (*p))
                lanes.addIfNotAlreadyThere (p);

        juce::Array<juce::var> described;

        for (auto* p : lanes)
        {
            auto lane = object();
            nameParameter (lane, *p, plugins);
            set (lane, "shown", shown.contains (automation::keyOf (*p)));
            set (lane, "points", automation::pointsOf (*p));
            described.add (lane);
        }

        addKept (described, plugins, keptLanes);
        return described;
    }

    /** The parameter a saved lane names, or nullptr. track: for sends (nullptr on the master). */
    te::AutomatableParameter* laneParameter (const juce::var& lane, te::VolumeAndPanPlugin* vp, te::AudioTrack* track,
                                             const std::vector<te::Plugin*>& plugins)
    {
        const auto target = lane["target"].toString();

        if (target == "volume" && vp != nullptr)
            return vp->volParam.get();

        if (target == "pan" && vp != nullptr)
            return vp->panParam.get();

        if (target == "trim" && track != nullptr)
            if (auto* input = channel::ensureInput (*track))
                return input->trimParam.get();

        if (target == "send" && track != nullptr)
            if (auto* send = sends::findSend (*track, (int) number (lane, "bus", -1.0)))
                return send->gain.get();

        if (target == "plugin")
        {
            const auto index = (int) number (lane, "plugin", -1.0);

            if (index >= 0 && index < (int) plugins.size() && plugins[(size_t) index] != nullptr)
                return automation::findBySavedId (*plugins[(size_t) index], lane["param"].toString());
        }

        return nullptr;
    }

    /** Restores what writeControls wrote. parameterOf: the parameter an entry names. */
    void readControls (te::Edit& edit, const juce::var& owner, const std::vector<te::Plugin*>& plugins,
                       const std::function<te::AutomatableParameter* (const juce::var&)>& parameterOf)
    {
        if (auto* controls = owner["midiControls"].getArray())
            for (const auto& control : *controls)
                if (auto* param = parameterOf (control))
                    midicontrol::link (edit, automation::keyOf (*param), std::make_pair ((int) number (control, "channel", 0.0), (int) number (control, "controller", -1.0)), nullptr);
                else
                    keepForLater (control, plugins, keptControls);
    }

    /** A track's automation: { mode, lanes } (see writeLanes), or void when there is none. */
    juce::var writeAutomation (te::AudioTrack& track)
    {
        const auto lanes = writeLanes (track.edit, automation::parametersOf (track), automation::shownLanes (track),
                                       instruments::userPlugins (track));
        const auto mode = automation::modeOf (track);

        if (lanes.isEmpty() && mode == te::AutomationMode::read)
            return {};

        auto a = object();
        set (a, "mode", automation::modeName (mode));
        set (a, "lanes", lanes);
        return a;
    }

    /** Restores what writeAutomation wrote, once the track's plugins and sends exist.
        plugins: the track's "plugins" entries in order (nullptr where one couldn't load). */
    void readAutomation (te::AudioTrack& track, const juce::var& a, const std::vector<te::Plugin*>& plugins)
    {
        if (! a.isObject())
            return;

        if (const auto mode = automation::modeFromString (a["mode"].toString()))
            automation::setMode (track, *mode);

        if (auto* lanes = a["lanes"].getArray())
        {
            for (const auto& lane : *lanes)
            {
                if (auto* param = laneParameter (lane, track.getVolumePlugin(), &track, plugins))
                {
                    automation::setPoints (*param, lane["points"], nullptr);

                    if (flag (lane, "shown", false))
                        automation::setShown (track, automation::keyOf (*param), true);
                }
                else
                {
                    keepForLater (lane, plugins, keptLanes);
                }
            }
        }
    }

    juce::var writeFolder (te::FolderTrack& folder)
    {
        auto t = object();
        set (t, "kind", "folder");
        set (t, "name", folders::nameOf (folder));
        set (t, "colour", "#" + folder.getColour().toDisplayString (false));
        set (t, "mute", folder.isMuted (false));
        set (t, "solo", folder.isSolo (false));

        if (auto* fader = folders::faderOf (folder))
            set (t, "volumeDb", te::volumeFaderPositionToDB (automation::userValueOf (*fader)));

        if (auto* vp = folders::volumeOf (folder))
            set (t, "pan", automation::userValueOf (*vp->panParam));

        if (folders::isVca (folder))
            set (t, "vca", true);

        // The bus it plays into (optional; absent = the master).
        if (const auto output = outputs::savedBusOf (folder); output >= 0)
            set (t, "output", output);

        if (folders::isCollapsed (folder))
            set (t, "collapsed", true);

        // Its volume and pan lanes, as the master's (optional; older builds play the folder at its
        // fader's level).
        if (const auto lanes = writeLanes (folder.edit, automation::folderParameters (folder), automation::shownLanes (folder), {});
            ! lanes.isEmpty())
        {
            auto a = object();
            set (a, "lanes", lanes);
            set (t, "automation", a);
        }

        writeControls (t, folder.edit, automation::folderParameters (folder), {});
        return t;
    }

    juce::var writeTrack (te::AudioTrack& track, const juce::File& bundleDir)
    {
        auto t = object();
        set (t, "kind", instruments::kindOf (track));
        set (t, "name", track.getName());
        set (t, "colour", "#" + track.getColour().toDisplayString (false));
        set (t, "mute", track.isMuted (false));
        set (t, "solo", track.isSolo (false));

        if (auto* vp = track.getVolumePlugin())
        {
            set (t, "volumeDb", te::volumeFaderPositionToDB (automation::userValueOf (*vp->volParam)));
            set (t, "pan", automation::userValueOf (*vp->panParam));
        }

        juce::Array<juce::var> plugins;
        for (auto* plugin : instruments::userPlugins (track))
            plugins.add (writePlugin (*plugin));
        set (t, "plugins", plugins);

        if (sends::isBus (track))
            set (t, "bus", sends::busNumberOf (track));

        // The bus it plays into (optional; absent = the master or its folder).
        if (const auto output = outputs::savedBusOf (track); output >= 0)
            set (t, "output", output);

        if (auto* vocal = vocals::pluginOf (track))
        {
            set (t, "voice", vocal->getVoicePath().isEmpty() ? juce::var() : juce::var (vocal->getVoicePath()));
            if (vocal->getSpeaker().isNotEmpty())
                set (t, "speaker", vocal->getSpeaker());
            set (t, "expression", vocal->getExpressionStrength());
            set (t, "language", vocal->getLanguage());
        }

        // Input trim and phase invert (optional since 11; absent = 0 dB, not inverted).
        if (auto* input = channel::inputOf (track))
        {
            if (const auto trim = automation::userValueOf (*input->trimParam); std::abs (trim) > 0.0001f)
                set (t, "trimDb", trim);
            if (input->invert.get())
                set (t, "invert", true);
        }

        juce::Array<juce::var> trackSends;
        for (auto* send : sends::sendsOf (track))
        {
            auto s = object();
            set (s, "bus", send->getBusNumber());
            set (s, "levelDb", te::volumeFaderPositionToDB (automation::userValueOf (*send->gain)));
            if (channel::isPreFader (*send))
                set (s, "pre", true); // optional since 11; absent = post-fader
            trackSends.add (s);
        }
        set (t, "sends", trackSends);

        juce::Array<juce::var> clips, folders;
        const auto takeFolders = takes::foldersOf (track);

        for (const auto& f : takeFolders)
        {
            auto folder = object();
            set (folder, "name", f.name);
            set (folder, "start", f.start);
            set (folder, "end", f.end);
            set (folder, "nextTake", f.nextTakeNumber);

            juce::Array<juce::var> folderTakes, comp;
            for (const auto& take : f.takes)
            {
                auto o = object();
                set (o, "id", take.id);
                set (o, "name", take.name);
                set (o, "source", sourcePathFor (take.file, bundleDir));
                set (o, "start", take.start);
                set (o, "end", take.end);
                set (o, "offset", take.offset);
                set (o, "gainDb", take.gainDb);
                if (take.speed != 1.0)          set (o, "speed", take.speed);
                if (take.pitch != 0.0)          set (o, "pitch", take.pitch);
                if (take.quality.isNotEmpty())  set (o, "stretchQuality", take.quality);
                folderTakes.add (o);
            }

            for (const auto& segment : f.comp)
            {
                auto o = object();
                set (o, "start", segment.start);
                set (o, "end", segment.end);
                set (o, "take", segment.take);
                comp.add (o);
            }

            set (folder, "takes", folderTakes);
            set (folder, "comp", comp);
            folders.add (folder);
        }

        for (auto* clip : track.getClips())
        {
            // A take folder's clips are rebuilt from the folder when the song opens.
            if (const auto folder = takes::folderIdOf (*clip);
                folder.isNotEmpty() && std::any_of (takeFolders.begin(), takeFolders.end(), [&] (const auto& f) { return f.id == folder; }))
                continue;

            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                clips.add (writeAudioClip (*wave, bundleDir));
            else if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                clips.add (writeMidiClip (*midi));
        }

        set (t, "clips", clips);

        if (! folders.isEmpty())
            set (t, "takeFolders", folders);

        if (auto a = writeAutomation (track); a.isObject())
            set (t, "automation", a);
        writeControls (t, track.edit, automation::parametersOf (track), instruments::userPlugins (track));

        // Frozen (optional since 11; absent = plays live): the file it plays and where.
        // A track playing its kept sound while a plugin is missing is saved as the live one it is.
        if (freeze::isFrozen (track) && ! keptsound::isStandingIn (track))
        {
            auto f = object();
            set (f, "file", sourcePathFor (freeze::fileOf (track), bundleDir));
            set (f, "start", freeze::startOf (track));
            set (t, "freeze", f);
        }

        return t;
    }
}

juce::var write (te::Edit& edit, const juce::File& bundleDir)
{
    auto project = object();
    set (project, "format", formatName);
    set (project, "version", currentVersion);
    set (project, "savedWith", juce::String (LABEL_PRODUCT_NAME) + " " + LABEL_PRODUCT_VERSION);

    if (edit.editPanLaw == te::PanLawLinear)
        set (project, "panLaw", "linear"); // since 19

    if (PlayedLevel::isIgnored (edit))
        set (project, "playedLevel", "ignored"); // since 20

    auto tempo = object();
    auto& tempoSequence = edit.tempoSequence;
    juce::Array<juce::var> changes;

    for (const auto& c : label::tempo::changesOf (edit))
    {
        auto change = object();
        set (change, "beat", c.beat);
        set (change, "bpm", c.bpm);
        if (c.ramp)
            set (change, "ramp", true); // since 18
        changes.add (change);
    }

    set (tempo, "changes", changes);

    auto* timeSig = tempoSequence.getTimeSig (0);
    set (tempo, "timeSignature", juce::Array<juce::var> { timeSig->numerator.get(), timeSig->denominator.get() });

    // Changes along the song (the first, at beat 0, is "timeSignature" above).
    juce::Array<juce::var> meters;
    for (const auto& m : label::tempo::metersOf (edit))
    {
        if (m.beat <= 0)
            continue;

        auto meter = object();
        set (meter, "beat", m.beat);
        set (meter, "numerator", m.numerator);
        meters.add (meter);
    }

    if (! meters.isEmpty())
        set (tempo, "meters", meters);
    set (project, "tempo", tempo);

    // Markers (absent = none), in beats like the tempo map.
    juce::Array<juce::var> markerList;
    for (const auto& m : label::markers::listOf (edit))
    {
        auto marker = object();
        set (marker, "id", m.id);
        set (marker, "beat", m.beat);
        set (marker, "name", m.name);
        if (m.colour.isNotEmpty())
            set (marker, "colour", m.colour);
        markerList.add (marker);
    }

    if (! markerList.isEmpty())
        set (project, "markers", markerList);

    // The song's key (absent = none: Chromatic).
    if (const auto key = songkey::describe (edit); ! key.isVoid())
        set (project, "key", key);

    // The user's notes on the song (absent = none).
    if (const auto notes = songnotes::textOf (edit); notes.isNotEmpty())
        set (project, "notes", notes);

    // The end marker (absent = automatic), looping and the metronome.
    auto playback = object();
    if (const auto end = songend::manualEnd (edit))
        set (playback, "end", *end);
    set (playback, "loop", songend::isLooping (edit));
    set (playback, "metronome", songend::isMetronomeOn (edit));

    if (songend::isCountInOn (edit))
        set (playback, "countIn", true);

    if (ripple::isOn (edit))
        set (playback, "ripple", true); // optional since 11 (arranging step 5)

    if (const auto range = songend::rangeOf (edit))
    {
        auto r = object();
        set (r, "start", range->getStart());
        set (r, "end", range->getEnd());
        set (playback, "range", r);
    }

    if (songend::isPunchOn (edit))
        set (playback, "punch", true);
    set (project, "playback", playback);

    auto master = object();
    if (auto mv = edit.getMasterVolumePlugin())
        set (master, "volumeDb", te::volumeFaderPositionToDB (automation::userValueOf (*mv->volParam)));

    juce::Array<juce::var> masterPlugins;
    juce::Array<te::Plugin*> masterPluginList;
    for (auto* plugin : edit.getMasterPluginList())
    {
        masterPlugins.add (writePlugin (*plugin));
        masterPluginList.add (plugin);
    }
    set (master, "plugins", masterPlugins);

    if (const auto lanes = writeLanes (edit, automation::masterParameters (edit), automation::shownMasterLanes (edit), masterPluginList);
        ! lanes.isEmpty())
    {
        auto a = object();
        set (a, "lanes", lanes);
        set (master, "automation", a);
    }

    writeControls (master, edit, automation::masterParameters (edit), masterPluginList);
    set (project, "master", master);

    juce::Array<juce::var> tracks;
    std::map<te::FolderTrack*, int> folderIndex; // a folder's entry in "tracks"

    for (auto* t : folders::tracksInOrder (edit))
    {
        if (auto* folder = dynamic_cast<te::FolderTrack*> (t))
        {
            folderIndex[folder] = tracks.size();
            tracks.add (writeFolder (*folder));
        }
        else if (auto* track = dynamic_cast<te::AudioTrack*> (t))
        {
            auto written = writeTrack (*track, bundleDir);

            if (auto* holder = folders::folderOf (*track); holder != nullptr && folderIndex.count (holder) > 0)
                set (written, "folder", folderIndex[holder]);

            tracks.add (written);
        }
    }

    // Sidechain keys (mixing step 3) as indexes into "tracks": ids aren't kept across a save.
    {
        // Entries in "tracks" as written above: a folder or an audio track each, in this order.
        std::map<te::AudioTrack*, int> indexOf;
        int entry = 0;

        for (auto* t : folders::tracksInOrder (edit))
        {
            if (auto* track = dynamic_cast<te::AudioTrack*> (t))
                indexOf[track] = entry++;
            else if (dynamic_cast<te::FolderTrack*> (t) != nullptr)
                ++entry;
        }

        for (const auto& [track, i] : indexOf)
        {
            const auto plugins = instruments::userPlugins (*track);

            for (int j = 0; j < plugins.size(); ++j)
                if (auto* key = sidechain::keyOf (*plugins[j]); key != nullptr && indexOf.count (key) > 0)
                    if (auto* written = tracks.getReference (i)["plugins"][j].getDynamicObject())
                        written->setProperty ("key", indexOf[key]);
        }
    }

    set (project, "tracks", tracks);
    return project;
}

/** A track panned off centre, or a pan that automation or a MIDI control moves. */
static bool pansAnything (const juce::var& project)
{
    const auto movesPan = [] (const juce::var& list)
    {
        const auto* entries = list.getArray();
        return entries != nullptr && std::any_of (entries->begin(), entries->end(), [] (const auto& e) { return e["target"].toString() == "pan"; });
    };

    const auto* tracks = project["tracks"].getArray();
    return tracks != nullptr && std::any_of (tracks->begin(), tracks->end(), [&] (const auto& t)
    {
        return number (t, "pan", 0.0) != 0.0 || movesPan (t["automation"]["lanes"]) || movesPan (t["midiControls"]);
    });
}

/** Whether any clip (a take in a folder included) has a Volume or Expression lane. */
static bool hasLevelLanes (const juce::var& value)
{
    if (const auto* list = value.getArray())
        return std::any_of (list->begin(), list->end(), hasLevelLanes);

    const auto* fields = value.getDynamicObject();
    if (fields == nullptr)
        return false;

    const auto& lanes = value["controllers"];
    if (lanes.hasProperty ("cc7") || lanes.hasProperty ("cc11"))
        return true;

    const auto& all = fields->getProperties();
    return std::any_of (all.begin(), all.end(), [] (const auto& field) { return hasLevelLanes (field.value); });
}

juce::Result migrate (juce::var& project)
{
    if (project["format"].toString() != formatName)
        return juce::Result::fail ("This isn't a " LABEL_PRODUCT_NAME " project file.");

    const auto version = (int) project["version"];

    if (version < 1)
        return juce::Result::fail ("The project file has no valid version.");

    if (version > currentVersion)
        return juce::Result::fail ("This project was saved by a newer version of " LABEL_PRODUCT_NAME
                                   ". Update the app to open it.");

    // Migration steps, oldest first; each moves the file up exactly one version.

    // v1 -> v2: a track's "type" becomes "kind" and it gains "plugins"; clips gain "kind".
    if ((int) project["version"] == 1)
    {
        if (auto* tracks = project["tracks"].getArray())
        {
            for (auto& t : *tracks)
            {
                if (auto* o = t.getDynamicObject())
                {
                    // Copy first: getProperty returns a reference into storage that setProperty may move.
                    const juce::var kind = o->getProperty ("type");
                    o->setProperty ("kind", kind);
                    o->removeProperty ("type");
                    o->setProperty ("plugins", juce::Array<juce::var>());

                    if (auto* clips = o->getProperty ("clips").getArray())
                        for (auto& clip : *clips)
                            if (auto* co = clip.getDynamicObject())
                                co->setProperty ("kind", "audio");
                }
            }
        }

        set (project, "version", 2);
    }

    // v2 -> v3: buses arrive; every track gains an (empty) "sends" list.
    if ((int) project["version"] == 2)
    {
        if (auto* tracks = project["tracks"].getArray())
            for (auto& t : *tracks)
                if (auto* o = t.getDynamicObject())
                    o->setProperty ("sends", juce::Array<juce::var>());

        set (project, "version", 3);
    }

    // v3 -> v4: vocal tracks arrive. Nothing in an older file changes; the bump keeps
    // older builds (which would drop vocal tracks) from opening newer songs.
    if ((int) project["version"] == 3)
        set (project, "version", 4);

    // v4 -> v5: the Vocal Editor adds note expression, clip curves and a track's auto-pitch
    // strength. All optional (absent = automatic), so older files need no changes.
    if ((int) project["version"] == 4)
        set (project, "version", 5);

    // v5 -> v6: vocal tracks get a lyrics language ("ja" or "en"). Absent = Japanese, which is
    // what older files are, so nothing changes.
    if ((int) project["version"] == 5)
        set (project, "version", 6);

    // v6 -> v7: audio tracks can hold "takeFolders" (nothing to convert).
    if ((int) project["version"] == 6)
        set (project, "version", 7);

    // v7 -> v8: the tempo map. One "bpm" becomes a one-entry list of changes.
    if ((int) project["version"] == 7)
    {
        if (auto* tempo = project["tempo"].getDynamicObject())
        {
            auto first = object();
            set (first, "beat", 0.0);
            set (first, "bpm", number (project["tempo"], "bpm", 120.0));
            tempo->setProperty ("changes", juce::Array<juce::var> { first });
            tempo->removeProperty ("bpm");
        }

        set (project, "version", 8);
    }

    // v8 -> v9: audio clips' fades and reverse (all optional; absent = none, forwards).
    if ((int) project["version"] == 8)
        set (project, "version", 9);

    // v9 -> v10: time-signature changes along the song ("tempo": { "meters" }; absent = none).
    if ((int) project["version"] == 9)
        set (project, "version", 10);

    // v10 -> v11: folder tracks ("kind": "folder", a track's "folder"; absent = none).
    if ((int) project["version"] == 10)
        set (project, "version", 11);

    // v11 -> v12: audio clips that follow the tempo ("followTempo", "bpm"; absent = as recorded).
    if ((int) project["version"] == 11)
        set (project, "version", 12);

    // v12 -> v13: an audio clip's own speed, pitch and stretch quality ("speed", "pitch",
    // "stretchQuality"; absent = as recorded).
    if ((int) project["version"] == 12)
        set (project, "version", 13);

    // v13 -> v14: an audio clip's warp markers ("warp": [[source, at], ...]; absent = none).
    if ((int) project["version"] == 13)
        set (project, "version", 14);

    // v14 -> v15: an audio clip's pitch edits ("pitchEdits": [[start, end, semitones], ...];
    // absent = none).
    if ((int) project["version"] == 14)
        set (project, "version", 15);

    // v15 -> v16: a pitch edit may flatten drift ([start, end, semitones, drift]; three values =
    // no flattening, as before).
    if ((int) project["version"] == 15)
        set (project, "version", 16);

    // v16 -> v17: a clip may repeat ("loop"; absent = plays once, as before).
    if ((int) project["version"] == 16)
        set (project, "version", 17);

    // v17 -> v18: a tempo change may glide to the next one's tempo ("ramp"; absent = a jump, as
    // before).
    if ((int) project["version"] == 17)
        set (project, "version", 18);

    // v18 -> v19: panning no longer doubles the side it goes to ("panLaw"). A song that pans
    // anything keeps the old way; in one that doesn't the two sound the same.
    if ((int) project["version"] == 18)
    {
        if (pansAnything (project))
            set (project, "panLaw", "linear");

        set (project, "version", 19);
    }

    // v19 -> v20: Label's own instruments hear Volume and Expression lanes ("playedLevel"). A song
    // that has one keeps playing without it; in one that doesn't nothing changes.
    if ((int) project["version"] == 19)
    {
        if (hasLevelLanes (project["tracks"]))
            set (project, "playedLevel", "ignored");

        set (project, "version", 20);
    }

    // A version bump without its step above would otherwise open old files as if they were current.
    if ((int) project["version"] != currentVersion)
        return juce::Result::fail ("No migration from project format version " + project["version"].toString()
                                   + " (a bug in " LABEL_PRODUCT_NAME ").");

    return juce::Result::ok();
}

juce::Result read (const juce::var& input, te::Edit& edit, const juce::File& bundleDir, juce::StringArray& warnings)
{
    auto project = input;

    if (auto result = migrate (project); result.failed())
        return result;

    edit.editPanLaw = project["panLaw"].toString() == "linear" ? te::PanLawLinear : te::PanLaw3dBSides;
    PlayedLevel::setIgnored (edit, project["playedLevel"].toString() == "ignored"); // before its instruments are made

    const auto& tempo = project["tempo"];

    // The time signature first: Tracktion's beats are counted in it.
    if (auto* sig = tempo["timeSignature"].getArray(); sig != nullptr && sig->size() == 2)
    {
        auto* timeSig = edit.tempoSequence.getTimeSig (0);
        timeSig->numerator = juce::jlimit (1, 32, (int) sig->getReference (0));
        timeSig->denominator = juce::jlimit (1, 32, (int) sig->getReference (1));
    }

    std::vector<label::tempo::Change> changes;

    if (auto* list = tempo["changes"].getArray())
        for (const auto& c : *list)
            changes.push_back ({ number (c, "beat", 0.0), juce::jlimit (label::tempo::minBpm, label::tempo::maxBpm, number (c, "bpm", 120.0)), (bool) c["ramp"] });

    if (changes.empty())
        changes.push_back ({ 0.0, 120.0 });

    changes.front().beat = 0.0; // the song's starting tempo, whatever the file says
    label::tempo::setChanges (edit, std::move (changes));

    // Time-signature changes, after the tempo map (they sit at beats).
    if (auto* list = tempo["meters"].getArray(); list != nullptr && ! list->isEmpty())
    {
        auto meters = label::tempo::metersOf (edit); // the song's own, set above
        meters.resize (1);

        for (const auto& m : *list)
            meters.push_back ({ number (m, "beat", 0.0), (int) number (m, "numerator", 0.0) });

        label::tempo::setMeters (edit, std::move (meters), label::tempo::denominatorOf (edit));
    }

    // Markers sit at beats, so after the tempo map too.
    std::vector<label::markers::Marker> markerList;
    if (auto* list = project["markers"].getArray())
        for (const auto& m : *list)
            markerList.push_back ({ m["id"].toString(), number (m, "beat", -1.0), m["name"].toString(), m["colour"].toString() });
    label::markers::setAll (edit, std::move (markerList));

    // The song's key (optional; one this build doesn't know is left out with a warning).
    if (const auto& key = project["key"]; key.isObject())
    {
        const label::songkey::Key k { (int) number (key, "root", -1.0), key["scale"].toString() };
        if (const auto error = label::songkey::check (k); error.isNotEmpty())
            warnings.addIfNotAlreadyThere ("The song's key was left out (" + error + ")");
        else
            label::songkey::setKey (edit, k, nullptr);
    }

    if (project["notes"].isString())
        label::songnotes::setText (edit, project["notes"].toString(), nullptr);

    const auto& playback = project["playback"];
    songend::setManualEnd (edit, playback.hasProperty ("end") ? std::optional<double> (number (playback, "end", 0.0)) : std::nullopt, nullptr);
    songend::setLooping (edit, playback.hasProperty ("loop") ? (bool) playback["loop"] : true);
    songend::setMetronome (edit, (bool) playback["metronome"]);
    songend::setCountIn (edit, (bool) playback["countIn"]);
    ripple::setOn (edit, (bool) playback["ripple"]);
    songend::setPunch (edit, (bool) playback["punch"]);

    if (const auto& range = playback["range"]; range.isObject())
        songend::setRange (edit, juce::Range<double> (number (range, "start", 0.0), number (range, "end", 0.0)));

    if (auto mv = edit.getMasterVolumePlugin())
        mv->setVolumeDb ((float) number (project["master"], "volumeDb", 0.0));

    std::vector<te::Plugin*> loadedMasterPlugins; // by index in "plugins", nullptr where one failed

    if (auto* masterPlugins = project["master"]["plugins"].getArray())
    {
        for (const auto& p : *masterPlugins)
        {
            loadedMasterPlugins.push_back (nullptr);
            auto state = juce::ValueTree::fromXml (p["state"].toString());

            if (! state.isValid())
            {
                warnings.add ("Couldn't read the settings of " + p["name"].toString() + " on the master");
                continue;
            }

            te::EditItemID::remapIDs (state, nullptr, edit);

            if (auto plugin = edit.getPluginCache().createNewPlugin (state))
            {
                auto& list = edit.getMasterPluginList();
                list.insertPlugin (plugin, list.size(), nullptr);
                plugin->setEnabled (flag (p, "enabled", true));
                loadedMasterPlugins.back() = plugin.get();

                if (isPlaceholder (*plugin))
                    warnings.add (notHere (p["name"].toString(), "the master"));
            }
            else
            {
                warnings.add (p["name"].toString() + " isn't available, so the master plays without it.");
            }
        }
    }

    if (auto* lanes = project["master"]["automation"]["lanes"].getArray())
    {
        for (const auto& lane : *lanes)
        {
            if (auto* param = laneParameter (lane, edit.getMasterVolumePlugin().get(), nullptr, loadedMasterPlugins))
            {
                automation::setPoints (*param, lane["points"], nullptr);

                if (flag (lane, "shown", false))
                    automation::setMasterShown (edit, automation::keyOf (*param), true);
            }
            else
            {
                keepForLater (lane, loadedMasterPlugins, keptLanes);
            }
        }
    }

    readControls (edit, project["master"], loadedMasterPlugins, [&] (const juce::var& c) { return laneParameter (c, edit.getMasterVolumePlugin().get(), nullptr, loadedMasterPlugins); });

    if (auto* tracks = project["tracks"].getArray())
    {
        std::map<int, te::FolderTrack*> foldersRead; // by index in "tracks"
        std::map<int, te::AudioTrack*> tracksRead;   // likewise
        std::vector<std::pair<te::Plugin*, int>> keysToSet; // an effect and its key's index
        std::vector<std::pair<te::Track*, int>> outputsRead; // a track or folder and the bus it plays into, by number

        for (int index = 0; index < tracks->size(); ++index)
        {
            const auto& t = tracks->getReference (index);
            const auto kind = t["kind"].toString();

            if (kind == "folder")
            {
                auto* folder = folders::create (edit, t["name"].toString(), juce::Colours::grey, te::TrackInsertPoint::getEndOfTracks (edit));

                if (folder != nullptr)
                    folders::setName (*folder, t["name"].toString(), nullptr);

                if (folder == nullptr)
                    return juce::Result::fail ("Couldn't create a folder.");

                if (const auto hex = t["colour"].toString().trimCharactersAtStart ("#"); hex.length() == 6 && hex.containsOnly ("0123456789abcdefABCDEF"))
                    folder->setColour (juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) hex.getHexValue32())));

                folder->setMute (flag (t, "mute", false));
                folder->setSolo (flag (t, "solo", false));

                if (flag (t, "vca", false))
                    folders::setVca (*folder, true, nullptr);

                if (auto* fader = folders::faderOf (*folder))
                    fader->setParameter (te::decibelsToVolumeFaderPosition ((float) number (t, "volumeDb", 0.0)), juce::sendNotification);

                if (auto* vp = folders::volumeOf (*folder))
                    vp->setPan ((float) number (t, "pan", 0.0));

                folders::setCollapsed (*folder, flag (t, "collapsed", false));

                const auto parameterOf = [&] (const juce::var& lane)
                {
                    return folders::isVca (*folder) ? (lane["target"].toString() == "volume" ? folders::faderOf (*folder) : nullptr)
                                                    : laneParameter (lane, folders::volumeOf (*folder), nullptr, {});
                };
                readControls (edit, t, {}, parameterOf);

                if (auto* lanes = t["automation"]["lanes"].getArray())
                {
                    for (const auto& lane : *lanes)
                    {
                        auto* param = parameterOf (lane);
                        if (param != nullptr)
                        {
                            automation::setPoints (*param, lane["points"], nullptr);

                            if (flag (lane, "shown", false))
                                automation::setShown (*folder, automation::keyOf (*param), true);
                        }
                    }
                }

                if (t.hasProperty ("output"))
                    outputsRead.push_back ({ folder, (int) number (t, "output", -1.0) });

                foldersRead[index] = folder;
                continue;
            }

            if (kind != "audio" && kind != "instrument" && kind != "bus" && kind != "vocal")
            {
                warnings.add ("Skipped a track of an unknown kind: " + kind);
                continue;
            }

            // In a folder read earlier (a bus never is): after its last track. Otherwise at the end.
            te::FolderTrack* holder = nullptr;
            if (t.hasProperty ("folder") && kind != "bus")
                if (const auto it = foldersRead.find ((int) t["folder"]); it != foldersRead.end())
                    holder = it->second;

            auto track = edit.insertNewAudioTrack (holder != nullptr ? te::TrackInsertPoint (holder, folders::tracksIn (*holder).getLast())
                                                                     : te::TrackInsertPoint::getEndOfTracks (edit),
                                                   nullptr);

            if (track == nullptr)
                return juce::Result::fail ("Couldn't create a track.");

            instruments::setKind (*track, kind);
            tracksRead[index] = track.get();

            if (kind == "bus")
            {
                const auto bus = (int) number (t, "bus", -1.0);

                if (bus < 0 || bus >= sends::maxBuses || sends::findBus (edit, bus) != nullptr)
                {
                    warnings.add ("Skipped a bus with an invalid number: " + t["name"].toString());
                    edit.deleteTrack (track.get());
                    continue;
                }

                sends::makeBus (*track, bus);
            }

            if (kind == "vocal")
            {
                if (auto plugin = vocals::create (edit))
                {
                    track->pluginList.insertPlugin (plugin, 0, nullptr);

                    if (auto* vocal = dynamic_cast<VocalPlugin*> (plugin.get()); vocal != nullptr && t.hasProperty ("expression"))
                        vocal->setExpressionStrength ((float) number (t, "expression", 1.0), nullptr);

                    if (auto* vocal = dynamic_cast<VocalPlugin*> (plugin.get()); vocal != nullptr && t["language"].isString())
                        vocal->setLanguage (t["language"].toString(), nullptr);

                    if (auto* vocal = dynamic_cast<VocalPlugin*> (plugin.get()); vocal != nullptr && t["voice"].isString())
                    {
                        // Kept as written: a song from another system (a Windows path on a Mac) isn't
                        // a path here, and juce::File would make it one under the current folder,
                        // which saving would then write over the real one.
                        const auto path = t["voice"].toString();
                        vocal->setVoicePath (path, nullptr);
                        vocal->setSpeaker (t["speaker"].toString(), nullptr);

                        if (! vocal->getVoiceFolder().isDirectory())
                            warnings.addIfNotAlreadyThere ("The voicebank for " + t["name"].toString() + " isn't at " + path
                                                           + " any more. Choose it again from the track.");
                    }
                }
            }

            juce::StringArray missingPlugins;
            std::vector<te::Plugin*> loadedPlugins; // by index in "plugins", nullptr where one failed

            if (auto* plugins = t["plugins"].getArray())
            {
                for (const auto& p : *plugins)
                {
                    loadedPlugins.push_back (nullptr);
                    auto state = juce::ValueTree::fromXml (p["state"].toString());

                    if (! state.isValid())
                    {
                        warnings.add ("Couldn't read the settings of " + p["name"].toString() + " on " + t["name"].toString());
                        continue;
                    }

                    te::EditItemID::remapIDs (state, nullptr, edit); // fresh ids for this edit

                    if (auto plugin = edit.getPluginCache().createNewPlugin (state))
                    {
                        instruments::appendUserPlugin (*track, plugin);
                        plugin->setEnabled (flag (p, "enabled", true));
                        loadedPlugins.back() = plugin.get();

                        if (isPlaceholder (*plugin))
                        {
                            missingPlugins.addIfNotAlreadyThere (p["name"].toString());
                            warnings.add (notHere (p["name"].toString(), t["name"].toString()));
                        }

                        if (auto* drums = dynamic_cast<DrumSampler*> (plugin.get()))
                            for (const auto& pad : drums->pads())
                                if (pad.file.isNotEmpty() && ! drums::fileOf (pad, bundleDir).existsAsFile())
                                    warnings.add ("The sound of " + pad.name + " on " + t["name"].toString() + " is missing: " + pad.file);
                        if (auto* sampler = dynamic_cast<Sampler*> (plugin.get()))
                            if (const auto sound = sampler->sound(); sound.file.isNotEmpty() && ! sampler::fileOf (sound, bundleDir).existsAsFile())
                                warnings.add ("The sound of the sampler on " + t["name"].toString() + " is missing: " + sound.file);

                        // Its key is set once every track exists (the saved state's id is stale).
                        // Removed rather than set to none: setSidechainSourceID ({}) writes "0"
                        // into every plugin's state, so a song saved again no longer matches.
                        plugin->state.removeProperty (te::IDs::sidechainSourceID, nullptr);
                        plugin->state.removeProperty (te::IDs::sidechainTrigger, nullptr);
                        if (p.hasProperty ("key"))
                            keysToSet.push_back ({ plugin.get(), (int) number (p, "key", -1.0) });
                    }
                    else
                    {
                        warnings.add (p["name"].toString() + " isn't available, so " + t["name"].toString() + " plays without it.");
                    }
                }
            }

            track->setName (t["name"].toString());

            // "#RRGGBB"; always opaque.
            if (const auto hex = t["colour"].toString().trimCharactersAtStart ("#"); hex.length() == 6 && hex.containsOnly ("0123456789abcdefABCDEF"))
                track->setColour (juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) hex.getHexValue32())));

            track->setMute (flag (t, "mute", false));
            track->setSolo (flag (t, "solo", false));

            if (auto* vp = track->getVolumePlugin())
            {
                vp->setVolumeDb ((float) number (t, "volumeDb", 0.0));
                vp->setPan ((float) number (t, "pan", 0.0));
            }

            if (t.hasProperty ("output"))
                outputsRead.push_back ({ track.get(), (int) number (t, "output", -1.0) });

            if (auto* trackSends = t["sends"].getArray(); trackSends != nullptr && kind != "bus")
            {
                for (const auto& s : *trackSends)
                {
                    const auto bus = (int) number (s, "bus", -1.0);

                    if (bus >= 0 && bus < sends::maxBuses && sends::findSend (*track, bus) == nullptr)
                        if (auto* send = sends::addSend (*track, bus, (float) juce::jlimit (-100.0, 6.0, number (s, "levelDb", 0.0))))
                            if (flag (s, "pre", false))
                                channel::setPreFader (*send, true, nullptr);
                }
            }

            if (t.hasProperty ("trimDb") || flag (t, "invert", false))
            {
                if (auto* input = channel::ensureInput (*track))
                {
                    input->trimParam->setParameter ((float) juce::jlimit ((double) ChannelInputPlugin::minTrimDb, (double) ChannelInputPlugin::maxTrimDb,
                                                                          number (t, "trimDb", 0.0)), juce::dontSendNotification);
                    input->invert.setValue (flag (t, "invert", false), nullptr);
                }
            }

            readAutomation (*track, t["automation"], loadedPlugins);
            readControls (edit, t, loadedPlugins, [&] (const juce::var& c) { return laneParameter (c, track->getVolumePlugin(), track.get(), loadedPlugins); });

            if (auto* clips = t["clips"].getArray(); clips != nullptr && kind != "bus")
            {
                for (const auto& c : *clips)
                {
                    const auto start = tracktion::TimePosition::fromSeconds (number (c, "start", 0.0));
                    const auto length = tracktion::TimeDuration::fromSeconds (juce::jmax (0.001, number (c, "length", 1.0)));
                    const auto offset = tracktion::TimeDuration::fromSeconds (juce::jmax (0.0, number (c, "offset", 0.0)));

                    if (c["kind"].toString() == "midi")
                    {
                        if (auto clip = track->insertMIDIClip (c["name"].toString(), { start, start + length }, nullptr))
                        {
                            clip->setOffset (offset);
                            if (flag (c, "mute", false))
                                clipedits::setMuted (*clip, true, nullptr);

                            if (auto* notes = c["notes"].getArray())
                            {
                                for (const auto& n : *notes)
                                {
                                    auto* note = clip->getSequence().addNote (juce::jlimit (0, 127, (int) n["pitch"]),
                                                                              tracktion::BeatPosition::fromBeats (juce::jmax (0.0, number (n, "start", 0.0))),
                                                                              tracktion::BeatDuration::fromBeats (juce::jmax (0.001, number (n, "length", 1.0))),
                                                                              juce::jlimit (1, 127, (int) number (n, "velocity", 100.0)), 0, nullptr);

                                    if (note != nullptr && n["lyric"].isString())
                                        vocals::setLyric (*note, n["lyric"].toString(), nullptr);

                                    if (note != nullptr)
                                    {
                                        vocals::setExpression (*note, { (float) number (n, "vibratoDepth", -1.0), (float) number (n, "vibratoRate", -1.0),
                                                                        (float) number (n, "vibratoDelay", -1.0), (float) number (n, "glide", -1.0) }, nullptr);
                                        vocals::setSoundEdits (*note, vocal::readSoundEdits (n), nullptr);
                                    }
                                }
                            }

                            controllers::setLanes (*clip, c["controllers"], nullptr);
                            miditakes::fromJson (*clip, c["takes"], c["take"]);

                            if (auto* curves = c["curves"].getDynamicObject())
                            {
                                for (const auto& [name, flat] : curves->getProperties())
                                {
                                    const auto param = vocals::paramNamed (name.toString());

                                    if (! param.has_value() || ! flat.isArray())
                                        continue;

                                    vocals::BeatCurve curve;
                                    for (int i = 0; i + 1 < flat.size(); i += 2)
                                        curve.emplace_back ((double) flat[i], (float) (double) flat[i + 1]);

                                    vocals::setCurve (*clip, *param, std::move (curve), nullptr);
                                }
                            }

                            if (c["voice"].isString() && c["voice"].toString().isNotEmpty())
                            {
                                const auto path = c["voice"].toString();
                                vocals::setVoicePath (*clip, path, nullptr);
                                vocals::setSpeaker (*clip, c["speaker"].toString(), nullptr);

                                if (! vocals::folderOfVoicePath (path).isDirectory())
                                    warnings.addIfNotAlreadyThere ("The voice for clip " + c["name"].toString() + " on " + t["name"].toString()
                                                                   + " isn't at " + path + " any more. Choose it again from the clip.");
                            }

                            readLoop (c, *clip);
                        }

                        continue;
                    }

                    const auto source = resolveSource (c["source"].toString(), bundleDir);

                    if (! source.existsAsFile())
                        warnings.addIfNotAlreadyThere ("Missing audio file: " + c["source"].toString());

                    auto clip = track->insertWaveClip (c["name"].toString(), source,
                                                       { { start, start + length }, offset }, false);

                    if (clip != nullptr)
                    {
                        playAsRecorded (*clip, { start, start + length }, offset);
                        clip->getSourceFileReference().setToFile (source, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
                        clip->setGainDB ((float) number (c, "gainDb", 0.0));
                        if (flag (c, "mute", false))
                            clipedits::setMuted (*clip, true, nullptr);

                        clipedits::Fades fades;
                        fades.in = number (c, "fadeIn", 0.0);
                        fades.out = number (c, "fadeOut", 0.0);
                        fades.inCurve = clipedits::curveNamed (c["fadeInCurve"].toString()).value_or (te::AudioFadeCurve::linear);
                        fades.outCurve = clipedits::curveNamed (c["fadeOutCurve"].toString()).value_or (te::AudioFadeCurve::linear);
                        clipedits::setFades (*clip, fades, nullptr);

                        // Its own speed, pitch and stretch quality (daw/ClipStretch), then the
                        // range as saved (a new speed scales it).
                        const auto clipName = clip->getName() + ": ";
                        if (const auto quality = clipstretch::qualityNamed (c["stretchQuality"].toString()))
                            clipstretch::setQuality (*clip, *quality);
                        if (const auto speed = number (c, "speed", 1.0); speed != 1.0)
                            if (const auto error = clipstretch::setSpeed (*clip, speed); error.isNotEmpty())
                                warnings.addIfNotAlreadyThere (clipName + error);
                        if (const auto pitch = number (c, "pitch", 0.0); pitch != 0.0)
                            if (const auto error = clipstretch::setPitch (*clip, pitch); error.isNotEmpty())
                                warnings.addIfNotAlreadyThere (clipName + error);
                        clip->setPosition ({ { start, start + length }, offset });

                        // Pitch edits: the clip plays its recording until the session finds
                        // (or makes) the corrected copy (daw/PitchEdits::sync).
                        if (auto* list = c["pitchEdits"].getArray())
                        {
                            std::vector<pitchedits::Shift> edits;
                            for (const auto& item : *list)
                                if (auto* e = item.getArray(); e != nullptr && (e->size() == 3 || e->size() == 4))
                                    edits.push_back ({ (double) (*e)[0], (double) (*e)[1], (double) (*e)[2],
                                                       e->size() == 4 ? (double) (*e)[3] : 0.0 });
                            // Not checked against the recording's length: one that's missing
                            // (an unplugged drive) keeps its edits for when it's found again.
                            if (const auto error = pitchedits::checkSavedEdits (*clip, edits); error.isNotEmpty())
                                warnings.addIfNotAlreadyThere (clip->getName() + ": its pitch edits were left out (" + error + ")");
                            else
                                pitchedits::restore (*clip, source, edits);
                        }

                        // Reversing moves the offset to play the same stretch backwards; the
                        // saved offset is already the reversed one, so it's put back.
                        if (flag (c, "reversed", false))
                        {
                            clip->setIsReversed (true);
                            clip->setOffset (offset);
                        }

                        // Following the tempo: its own tempo back, and the timeline range as saved
                        // (the song's tempo map is already in place).
                        if (flag (c, "followTempo", false))
                        {
                            const auto followError = cliptempo::setFollows (*clip, true, number (c, "bpm", 0.0));
                            if (followError.isNotEmpty())
                                warnings.addIfNotAlreadyThere (clip->getName() + ": " + followError);
                            clip->setPosition ({ { start, start + length }, offset });

                            // Warp markers: only a clip that follows the tempo is warped.
                            if (auto* list = c["warp"].getArray())
                            {
                                std::vector<warp::Marker> markers;
                                for (const auto& pair : *list)
                                    if (auto* m = pair.getArray(); m != nullptr && m->size() == 2)
                                        markers.push_back ({ (double) (*m)[0], (double) (*m)[1] });
                                if (followError.isNotEmpty())
                                    warnings.addIfNotAlreadyThere (clip->getName() + ": its warp markers were left out (it can't follow the tempo).");
                                else if (warp::restore (*clip, markers) > 0)
                                    warnings.addIfNotAlreadyThere (clip->getName() + ": warp markers out of order, or playing a stretch faster than 4x or slower than 0.25x, were left out.");
                            }
                        }

                        readLoop (c, *clip);
                    }
                }
            }

            if (auto* folders = t["takeFolders"].getArray(); folders != nullptr && kind == "audio")
            {
                for (const auto& folder : *folders)
                {
                    takes::Folder f;
                    f.id = takes::newId (edit);
                    f.name = folder["name"].toString();
                    f.start = number (folder, "start", 0.0);
                    f.end = number (folder, "end", 0.0);

                    if (auto* list = folder["takes"].getArray())
                    {
                        for (const auto& take : *list)
                        {
                            const auto source = resolveSource (take["source"].toString(), bundleDir);

                            if (! source.existsAsFile())
                                warnings.addIfNotAlreadyThere ("Missing audio file: " + take["source"].toString());

                            f.takes.push_back ({ (int) number (take, "id", 0.0), take["name"].toString(), source,
                                                 number (take, "start", 0.0), number (take, "end", 0.0),
                                                 number (take, "offset", 0.0), number (take, "gainDb", 0.0),
                                                 // As saved, within what a clip takes (daw/ClipStretch).
                                                 juce::jlimit (clipstretch::minSpeed, clipstretch::maxSpeed, number (take, "speed", 1.0)),
                                                 juce::jlimit (-clipstretch::maxSemitones, clipstretch::maxSemitones, number (take, "pitch", 0.0)),
                                                 clipstretch::qualityNamed (take["stretchQuality"].toString()).has_value() ? take["stretchQuality"].toString() : juce::String() });
                        }
                    }

                    if (auto* list = folder["comp"].getArray())
                        for (const auto& segment : *list)
                            f.comp.push_back ({ number (segment, "start", 0.0), number (segment, "end", 0.0), (int) number (segment, "take", -1.0) });

                    f.nextTakeNumber = std::max ((int) number (folder, "nextTake", 1.0), (int) f.takes.size() + 1);

                    if (! f.takes.empty() && f.end > f.start)
                        takes::store (*track, f, nullptr);
                }
            }

            // Frozen, once its plugins are there. Without its file it plays live.
            if (const auto& f = t["freeze"]; f.isObject() && kind != "bus")
            {
                const auto file = resolveSource (f["file"].toString(), bundleDir);

                if (file.existsAsFile())
                    freeze::freeze (*track, file, number (f, "start", 0.0), nullptr);
                else
                    warnings.add (t["name"].toString() + " was frozen, but its freeze file is missing: it plays live.");
            }

            // A plugin it needs isn't here: it plays the sound kept from when it was (daw/KeptSound).
            if (! missingPlugins.isEmpty() && ! freeze::isFrozen (*track))
                if (const auto kept = keptsound::find (bundleDir, project, t))
                {
                    keptsound::standIn (*track, *kept);
                    for (const auto& name : missingPlugins)
                        if (const auto i = warnings.indexOf (notHere (name, t["name"].toString())); i >= 0)
                            warnings.set (i, name + " isn't available, so " + t["name"].toString()
                                                 + (kept->current ? " plays the sound kept from when it was."
                                                                  : " plays the sound kept from when it was. The track was changed after that."));
                }
        }

        // Once every bus is there. A file that sends buses round in a circle would never stop playing.
        for (const auto& [track, busNumber] : outputsRead)
            if (auto* bus = sends::findBus (edit, busNumber); bus != nullptr && bus != track && ! outputs::busesAfter (*bus).contains (dynamic_cast<te::AudioTrack*> (track)))
                outputs::setSavedBus (*track, busNumber, nullptr);
            else
                warnings.add ((dynamic_cast<te::FolderTrack*> (track) != nullptr ? folders::nameOf (*dynamic_cast<te::FolderTrack*> (track)) : track->getName()) + " plays into the master: the bus it played into can't be used.");

        for (const auto& [plugin, keyIndex] : keysToSet)
        {
            const auto found = tracksRead.find (keyIndex);

            if (found == tracksRead.end() || ! sidechain::setKey (*plugin, found->second))
                warnings.add (plugin->getName() + " lost its sidechain key (the key track isn't in the song).");
        }
    }

    outputs::sync (edit); // every bus is there now
    return juce::Result::ok();
}

} // namespace label::format
