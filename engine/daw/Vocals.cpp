#include "daw/Vocals.h"
#include "vocal/core/VocalScore.h"
#include "daw/Freeze.h"
#include "daw/Instruments.h"
#include "vocal/english/Arpasing.h"
#include "vocal/english/English.h"

namespace label::vocals
{

namespace
{
    const juce::Identifier lyricProperty ("lyric");
    const juce::Identifier curvesType ("LABEL_CURVES");

    // Per-note expression: absent means automatic.
    const juce::Identifier vibratoDepthProperty ("vibratoDepth"), vibratoRateProperty ("vibratoRate"),
                           vibratoDelayProperty ("vibratoDelay"), glideProperty ("glide");
    const juce::Identifier soundsProperty ("sounds"), soundsForProperty ("soundsFor");
    // A clip's own voice. Not "voice": the name is Label's own, so it can't meet a Tracktion property.
    const juce::Identifier clipVoiceProperty ("labelVoice"), clipSpeakerProperty ("labelSpeaker");

    float optional (const juce::ValueTree& state, const juce::Identifier& id)
    {
        const auto v = state.getProperty (id);
        return v.isVoid() ? -1.0f : (float) v;
    }

    void setOptional (juce::ValueTree& state, const juce::Identifier& id, float value, juce::UndoManager* um)
    {
        if (value < 0)
            state.removeProperty (id, um);
        else if (optional (state, id) != value)
            state.setProperty (id, value, um);
    }

    /** Midi clips of a track, in the track's clip order. */
    juce::Array<te::MidiClip*> midiClipsOf (te::AudioTrack& track)
    {
        juce::Array<te::MidiClip*> clips;

        for (auto* clip : track.getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                clips.add (midi);

        return clips;
    }
}

te::Plugin::Ptr create (te::Edit& edit)
{
    return edit.getPluginCache().createNewPlugin (VocalPlugin::xmlTypeName, {});
}

bool isVocal (const te::Track& track)
{
    return instruments::kindOf (track) == "vocal";
}

VocalPlugin* pluginOf (te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* vocal = dynamic_cast<VocalPlugin*> (plugin))
            return vocal;

    return nullptr;
}

juce::String lyricOf (const te::MidiNote& note)
{
    const auto lyric = note.state.getProperty (lyricProperty).toString();
    return lyric.isNotEmpty() ? lyric : juce::String (defaultLyric);
}

void setLyric (te::MidiNote& note, const juce::String& lyric, juce::UndoManager* um)
{
    note.state.setProperty (lyricProperty, lyric.trim(), um);
}

vocal::NoteExpression expressionOf (const te::MidiNote& note)
{
    return { optional (note.state, vibratoDepthProperty), optional (note.state, vibratoRateProperty),
             optional (note.state, vibratoDelayProperty), optional (note.state, glideProperty) };
}

void setExpression (te::MidiNote& note, const vocal::NoteExpression& e, juce::UndoManager* um)
{
    setOptional (note.state, vibratoDepthProperty, e.vibratoDepth < 0 ? -1.0f : juce::jmin (e.vibratoDepth, 2.0f), um);
    setOptional (note.state, vibratoRateProperty, e.vibratoRate <= 0 ? -1.0f : juce::jlimit (1.0f, 12.0f, e.vibratoRate), um);
    setOptional (note.state, vibratoDelayProperty, e.vibratoDelay < 0 ? -1.0f : juce::jmin (e.vibratoDelay, 10.0f), um);
    setOptional (note.state, glideProperty, e.glide < 0 ? -1.0f : juce::jmin (e.glide, 1.0f), um);
}

//==============================================================================
// One definition for Label and the plugin (vocal/core/VocalScore).
const char* nameOf (vocal::Param p)                             { return vocal::paramName (p); }
std::optional<vocal::Param> paramNamed (const juce::String& n)  { return vocal::paramNamed (n); }
juce::Range<float> rangeOf (vocal::Param p)                     { return vocal::paramRange (p); }

BeatCurve curveOf (const te::MidiClip& clip, vocal::Param p)
{
    BeatCurve curve;
    const auto text = clip.state.getChildWithName (curvesType).getProperty (nameOf (p)).toString();
    juce::StringArray values;
    values.addTokens (text, " ", {});
    values.removeEmptyStrings();

    for (int i = 0; i + 1 < values.size(); i += 2)
        curve.emplace_back (values[i].getDoubleValue(), values[i + 1].getFloatValue());

    return curve;
}

void setCurve (te::MidiClip& clip, vocal::Param p, BeatCurve curve, juce::UndoManager* um)
{
    std::stable_sort (curve.begin(), curve.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    const auto range = rangeOf (p);

    // "beat value beat value ..." in one property: compact in the edit and one undo step per change.
    juce::String text;
    for (const auto& [beat, value] : curve)
    {
        if (! std::isfinite (beat) || ! std::isfinite (value))
            continue;

        if (text.isNotEmpty())
            text << " ";

        text << juce::String (beat, 4) << " " << juce::String (range.clipValue (value), 3);
    }

    auto curves = clip.state.getChildWithName (curvesType);

    if (! curves.isValid())
    {
        if (text.isEmpty())
            return;

        curves = juce::ValueTree (curvesType);
        clip.state.appendChild (curves, um);
    }

    if (text.isEmpty())
        curves.removeProperty (nameOf (p), um);
    else if (curves.getProperty (nameOf (p)).toString() != text)
        curves.setProperty (nameOf (p), text, um);
}

std::vector<vocal::VocalNote> notesOf (te::AudioTrack& track)
{
    std::vector<vocal::VocalNote> notes;
    int source = 0;

    for (auto* midi : midiClipsOf (track))
    {
        const auto visible = midi->getPosition().time;

        for (auto* note : midi->getSequence().getNotes())
        {
            const auto id = source++;

            if (midi->isMuted() || note->isMute())
                continue;

            const auto range = note->getEditTimeRange (*midi).getIntersectionWith (visible);

            if (range.getLength().inSeconds() < 0.01)
                continue;

            notes.push_back ({ range.getStart().inSeconds(), range.getEnd().inSeconds(), note->getNoteNumber(),
                               lyricOf (*note), (float) note->getVelocity() / 100.0f, expressionOf (*note), id,
                               false, soundEditsOf (*note).forLyric (lyricOf (*note)) });
        }
    }

    return notes;
}

vocal::SoundEdits soundEditsOf (const te::MidiNote& note)
{
    const auto json = note.state.getProperty (soundsProperty).toString();

    if (json.isEmpty())
        return {};

    auto* o = new juce::DynamicObject();
    o->setProperty ("sounds", juce::JSON::parse (json));
    o->setProperty ("soundsFor", note.state.getProperty (soundsForProperty));
    return vocal::readSoundEdits (juce::var (o));
}

void setSoundEdits (te::MidiNote& note, const vocal::SoundEdits& edits, juce::UndoManager* um)
{
    juce::DynamicObject written;
    vocal::writeSoundEdits (edits, written);

    if (! written.hasProperty ("sounds"))
    {
        note.state.removeProperty (soundsProperty, um);
        note.state.removeProperty (soundsForProperty, um);
        return;
    }

    const auto json = juce::JSON::toString (written.getProperty ("sounds"), true);

    if (note.state.getProperty (soundsProperty).toString() != json)
        note.state.setProperty (soundsProperty, json, um);

    if (note.state.getProperty (soundsForProperty).toString() != written.getProperty ("soundsFor").toString())
        note.state.setProperty (soundsForProperty, written.getProperty ("soundsFor"), um);
}

juce::String voicePathOf (const te::MidiClip& clip)
{
    return clip.state.getProperty (clipVoiceProperty).toString();
}

void setVoicePath (te::MidiClip& clip, const juce::String& path, juce::UndoManager* um)
{
    if (path.isEmpty())
    {
        clip.state.removeProperty (clipVoiceProperty, um);
        clip.state.removeProperty (clipSpeakerProperty, um);
    }
    else if (voicePathOf (clip) != path)
        clip.state.setProperty (clipVoiceProperty, path, um);
}

juce::String speakerOf (const te::MidiClip& clip)
{
    return clip.state.getProperty (clipSpeakerProperty).toString();
}

void setSpeaker (te::MidiClip& clip, const juce::String& speaker, juce::UndoManager* um)
{
    if (speaker.isEmpty())
        clip.state.removeProperty (clipSpeakerProperty, um);
    else
        clip.state.setProperty (clipSpeakerProperty, speaker, um);
}

juce::String sungSpeakerOf (const te::MidiClip& clip, const VocalPlugin& plugin)
{
    return voicePathOf (clip).isNotEmpty() ? speakerOf (clip) : plugin.getSpeaker();
}

juce::String sungVoicePathOf (const te::MidiClip& clip, const VocalPlugin& plugin)
{
    const auto own = voicePathOf (clip);
    return own.isNotEmpty() ? own : plugin.getVoicePath();
}

juce::File folderOfVoicePath (const juce::String& path)
{
    return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
}

namespace
{
    // Paths as written, perhaps on another system: juce::File only knows this one's.
    juce::String lastPart (const juce::String& path)   { return path.trimCharactersAtEnd ("/\\").fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false); }
    juce::String restOf (const juce::String& path)     { return path.trimCharactersAtEnd ("/\\").dropLastCharacters (lastPart (path).length()); }

    /** Every voice path of the song's vocal tracks and their clips, and how to change it. */
    template <typename Visit>
    void forEachVoicePath (te::Edit& edit, Visit&& visit)
    {
        for (auto* track : te::getAudioTracks (edit))
            if (auto* plugin = pluginOf (*track); plugin != nullptr && ! freeze::isFrozen (*track))
            {
                visit (plugin->getVoicePath(), [plugin] (const juce::String& path, juce::UndoManager* um) { plugin->setVoicePath (path, um); });
                for (auto* clip : midiClipsOf (*track))
                    visit (voicePathOf (*clip), [clip] (const juce::String& path, juce::UndoManager* um) { setVoicePath (*clip, path, um); });
            }
    }

    bool isMissing (const juce::String& path)
    {
        return path.isNotEmpty() && ! folderOfVoicePath (path).isDirectory();
    }
}

MovedVoices movedWith (te::Edit& edit, const juce::String& missing, const juce::File& found)
{
    if (! isMissing (missing) || ! lastPart (missing).equalsIgnoreCase (found.getFileName()))
        return {};

    MovedVoices moved { { missing, found } };
    forEachVoicePath (edit, [&] (const juce::String& path, const auto&)
    {
        const auto known = std::any_of (moved.begin(), moved.end(), [&] (const auto& m) { return m.first == path; });
        if (known || ! isMissing (path) || restOf (path) != restOf (missing))
            return;
        if (const auto beside = found.getSiblingFile (lastPart (path)); beside.isDirectory())
            moved.emplace_back (path, beside);
    });
    return moved;
}

int follow (te::Edit& edit, const MovedVoices& moved, juce::UndoManager* um)
{
    int changed = 0;
    forEachVoicePath (edit, [&] (const juce::String& path, const auto& change)
    {
        for (const auto& [was, now] : moved)
            if (path == was)
            {
                change (now.getFullPathName(), um);
                ++changed;
                break;
            }
    });
    return changed;
}

NoteRef sourceOf (te::AudioTrack& track, int source)
{
    for (auto* midi : midiClipsOf (track))
    {
        const auto count = midi->getSequence().getNotes().size();

        if (source < count)
            return { midi, source };

        source -= count;
    }

    return {};
}

vocal::Expression expressionOf (te::AudioTrack& track)
{
    vocal::Expression expression;

    if (auto* plugin = pluginOf (track))
        expression.strength = plugin->getExpressionStrength();

    for (int p = 0; p < (int) vocal::Param::count; ++p)
    {
        auto& points = expression.curves[(size_t) p].points;

        for (auto* midi : midiClipsOf (track))
        {
            const auto beats = curveOf (*midi, (vocal::Param) p);

            if (midi->isMuted() || beats.empty())
                continue;

            // The clip's part of the curve, with its values exactly at the clip's edges; outside
            // the clip, back to 0 (a millisecond later, so the edge isn't a slope).
            vocal::Curve inBeats;
            for (const auto& [beat, value] : beats)
                inBeats.points.emplace_back (beat, value);

            const auto visible = midi->getPosition().time;
            const auto firstBeat = midi->getContentBeatAtTime (visible.getStart()).inBeats();
            const auto lastBeat = midi->getContentBeatAtTime (visible.getEnd()).inBeats();
            const auto timeOf = [midi] (double beat) { return midi->getTimeOfContentBeat (tracktion::BeatPosition::fromBeats (beat)).inSeconds(); };

            // An edge point only where the curve crosses the clip's edge (one inside the clip
            // starts and ends on its own points).
            if (beats.front().first < firstBeat)
            {
                points.emplace_back (visible.getStart().inSeconds() - 0.001, 0.0f);
                points.emplace_back (visible.getStart().inSeconds(), inBeats.valueAt (firstBeat));
            }

            for (const auto& [beat, value] : beats)
                if (beat >= firstBeat && beat <= lastBeat)
                    points.emplace_back (timeOf (beat), value);

            if (beats.back().first > lastBeat)
            {
                points.emplace_back (visible.getEnd().inSeconds(), inBeats.valueAt (lastBeat));
                points.emplace_back (visible.getEnd().inSeconds() + 0.001, 0.0f);
            }
        }

        std::stable_sort (points.begin(), points.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

        // A curve that is 0 everywhere is no curve (keeps undrawn clips out of the render keys).
        if (std::all_of (points.begin(), points.end(), [] (const auto& pt) { return pt.second == 0.0f; }))
            points.clear();
    }

    return expression;
}

namespace
{
    /** Who sings a voice folder's notes on a track, and how: a DiffSinger voice through the voice
        helper (its lyrics as they are: it has a dictionary per language), a UTAU voicebank with its
        recordings (English lyrics converted to its Japanese sounds first). Null and the reason in
        `error` if the voice can't sing. */
    vocal::TrackRenderer::Part singerFor (const juce::String& path, const juce::String& speaker, const juce::String& language,
                                          std::vector<vocal::VocalNote> notes, juce::String& error)
    {
        vocal::TrackRenderer::Part part;
        const auto folder = folderOfVoicePath (path);

        if (folder == juce::File())
        {
            if (path.isNotEmpty())
                error = "The voicebank isn't at " + path + " on this computer. Choose it again.";

            return part;
        }

        juce::SharedResourcePointer<vocal::VocalEngine> engine;

        // English lyrics on a UTAU bank become the sounds that sing them here, so the renderer
        // and its cache only ever see what is actually sung.
        part.singer = vocal::singerFor (*engine, folder, language, notes, error, speaker);
        part.notes = std::move (notes);

        // DiffSinger: drafts while editing, full quality while exporting (VocalEngine::getRenderQuality).
        if (engine->isDiffSinger (folder))
            part.quality = engine->getRenderQuality();

        return part;
    }
}

juce::String updateRenderer (te::AudioTrack& track, std::map<juce::String, juce::String>* errorsByVoice)
{
    auto* plugin = pluginOf (track);

    if (plugin == nullptr)
        return {};

    // Which voice sings each note: its clip's own, else the track's. Notes are numbered clip by
    // clip (notesOf), so each clip owns a run of sources.
    const auto trackVoice = plugin->getVoicePath();
    std::vector<std::pair<int, te::MidiClip*>> clipEnds; // first source after the clip, the clip
    int count = 0;

    for (auto* midi : midiClipsOf (track))
        clipEnds.emplace_back (count += midi->getSequence().getNotes().size(), midi);

    // The track's voice always, so its error shows on the track even when every clip has its own.
    std::map<std::pair<juce::String, juce::String>, std::vector<vocal::VocalNote>> byVoice; // by path and colour
    const auto trackSpeaker = plugin->getSpeaker();
    byVoice[{ trackVoice, trackSpeaker }] = {};
    std::map<juce::String, juce::String> clipNames; // a clip's own voice -> a clip that uses it
    auto clipEnd = clipEnds.begin();

    for (auto& note : notesOf (track))
    {
        while (clipEnd != clipEnds.end() && note.source >= clipEnd->first)
            ++clipEnd;

        auto path = clipEnd != clipEnds.end() ? sungVoicePathOf (*clipEnd->second, *plugin) : trackVoice;
        auto speaker = clipEnd != clipEnds.end() ? sungSpeakerOf (*clipEnd->second, *plugin) : trackSpeaker;

        if (path != trackVoice && clipNames.count (path) == 0)
            clipNames[path] = clipEnd->second->getName();

        byVoice[{ path, speaker }].push_back (std::move (note));
    }

    std::vector<vocal::TrackRenderer::Part> parts;
    juce::String trackError, clipError;

    for (auto& [voice, notes] : byVoice)
    {
        const auto& [path, speaker] = voice;
        juce::String error;
        parts.push_back (singerFor (path, speaker, plugin->getLanguage(), std::move (notes), error));

        if (error.isEmpty())
            continue;

        if (errorsByVoice != nullptr)
            (*errorsByVoice)[path] = error;

        if (path == trackVoice)
            trackError = error;
        else if (clipError.isEmpty())
            clipError = "Clip \"" + clipNames[path] + "\": " + error;
    }

    // A muted track still renders: unmuting it should be instant.
    plugin->getRenderer().setScore (std::move (parts), expressionOf (track));
    return trackError.isNotEmpty() ? trackError : clipError;
}

bool waitUntilRendered (te::Edit& edit, int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    for (auto* track : te::getAudioTracks (edit))
    {
        if (auto* plugin = pluginOf (*track))
        {
            const auto left = (int) end - (int) juce::Time::getMillisecondCounter();

            if (left <= 0 || ! plugin->getRenderer().waitUntilReady (left))
                return false;
        }
    }

    return true;
}

} // namespace label::vocals
