#include "daw/Vocals.h"
#include "vocal/core/VocalScore.h"
#include "daw/Instruments.h"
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

juce::String updateRenderer (te::AudioTrack& track)
{
    auto* plugin = pluginOf (track);

    if (plugin == nullptr)
        return {};

    const auto folder = plugin->getVoiceFolder();
    juce::String error;
    std::shared_ptr<const vocal::Voicebank> bank;

    // A path from another system (a song made on Windows, opened on a Mac): nothing to load here.
    if (folder == juce::File() && plugin->getVoicePath().isNotEmpty())
        error = "The voicebank isn't at " + plugin->getVoicePath() + " on this computer. Choose it again from the track.";

    if (folder != juce::File())
    {
        juce::SharedResourcePointer<vocal::VocalEngine> engine;

        // A DiffSinger voice: checked here (its settings, its vocoder), sung by the voice helper.
        // Its lyrics go to the voice as they are: it has its own dictionary per language.
        if (engine->isDiffSinger (folder))
        {
            std::shared_ptr<const vocal::PhraseSinger> singer;

            if (auto voice = engine->getDiffSingerVoice (folder, plugin->getLanguage(), error))
            {
                try
                {
                    const auto vocoders = engine->getVocodersFolder();
                    const auto vocoder = vocal::diffsinger::findVocoder (*voice, vocoders);

                    if (const auto why = vocal::diffsinger::mismatch (*voice, vocoder); ! why.empty())
                        error = juce::String::fromUTF8 (why.c_str());
                    else
                        singer = vocal::singDiffSinger (*engine, { folder, plugin->getLanguage(), vocoders });
                }
                catch (const std::exception& e)
                {
                    error = juce::String::fromUTF8 (e.what());
                }
            }

            // Drafts while editing, full quality while exporting (VocalEngine::getRenderQuality).
            plugin->getRenderer().setScore (singer, notesOf (track), expressionOf (track), engine->getRenderQuality());
            return error;
        }

        bank = engine->getVoicebank (folder, error);
    }

    // English lyrics are sung with the bank's Japanese sounds: converted here, so the renderer
    // and its cache only ever see what is actually sung.
    auto notes = notesOf (track);

    if (bank != nullptr && plugin->getLanguage() == "en")
        notes = vocal::english::toJapanese (std::move (notes), *bank);

    // A muted track still renders: unmuting it should be instant.
    plugin->getRenderer().setScore (bank, std::move (notes), expressionOf (track));
    return error;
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
