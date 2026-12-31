#include "vocal/core/VocalScore.h"
#include "vocal/english/English.h"
#include "vocal/utau/Kana.h"
#include "vocal/utau/TextEncoding.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <cmath>

namespace label::vocal
{

namespace
{
    /** A note shorter than this (beats) is dropped: nothing could be sung in it. */
    constexpr double shortestNote = 1.0 / 128.0;

    double number (const juce::var& object, const char* name, double fallback)
    {
        const auto& v = object[name];
        if (! (v.isDouble() || v.isInt() || v.isInt64()))
            return fallback;
        const auto d = (double) v;
        return std::isfinite (d) ? d : fallback;
    }

    /** A note's expression, kept to what Label's own vocal tracks allow (vocals::setExpression). */
    NoteExpression limited (NoteExpression e)
    {
        e.vibratoDepth = e.vibratoDepth < 0 ? -1.0f : juce::jmin (e.vibratoDepth, 2.0f);
        e.vibratoRate = e.vibratoRate <= 0 ? -1.0f : juce::jlimit (1.0f, 12.0f, e.vibratoRate);
        e.vibratoDelay = e.vibratoDelay < 0 ? -1.0f : juce::jmin (e.vibratoDelay, 10.0f);
        e.glide = e.glide < 0 ? -1.0f : juce::jmin (e.glide, 1.0f);
        return e;
    }
}

const char* paramName (Param p)
{
    switch (p)
    {
        case Param::pitch:   return "pitch";
        case Param::volume:  return "volume";
        case Param::gender:  return "gender";
        case Param::tension: return "tension";
        case Param::breath:  return "breath";
        case Param::count:   break;
    }

    return "";
}

std::optional<Param> paramNamed (const juce::String& name)
{
    for (int i = 0; i < (int) Param::count; ++i)
        if (name == paramName ((Param) i))
            return (Param) i;

    return std::nullopt;
}

juce::Range<float> paramRange (Param p)
{
    switch (p)
    {
        case Param::pitch:   return { -1200.0f, 1200.0f };
        case Param::volume:  return { -48.0f, 12.0f };
        default:             return { -1.0f, 1.0f };
    }
}

bool Score::isEmpty() const
{
    return notes.empty() && std::all_of (curves.begin(), curves.end(), [] (const auto& c) { return c.empty(); });
}

Score tidied (Score score)
{
    auto& notes = score.notes;
    notes.erase (std::remove_if (notes.begin(), notes.end(), [] (const ScoreNote& n)
                 {
                     return ! std::isfinite (n.start) || ! std::isfinite (n.length) || n.start < 0 || n.length < shortestNote;
                 }),
                 notes.end());

    for (auto& n : notes)
    {
        n.pitch = juce::jlimit (0, 127, n.pitch);
        n.velocity = juce::jlimit (1, 127, n.velocity);
        n.lyric = n.lyric.trim();
        n.expression = limited (n.expression);
    }

    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    for (int p = 0; p < (int) Param::count; ++p)
    {
        auto& curve = score.curves[(size_t) p];
        const auto range = paramRange ((Param) p);
        curve.erase (std::remove_if (curve.begin(), curve.end(), [] (const auto& pt)
                     {
                         return ! std::isfinite (pt.first) || ! std::isfinite (pt.second);
                     }),
                     curve.end());

        for (auto& pt : curve)
            pt.second = range.clipValue (pt.second);

        std::stable_sort (curve.begin(), curve.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    }

    score.strength = std::isfinite (score.strength) ? juce::jlimit (0.0f, 2.0f, score.strength) : 1.0f;
    return score;
}

void writeJson (const Score& score, juce::DynamicObject& object)
{
    juce::Array<juce::var> notes;

    for (const auto& note : score.notes)
    {
        auto n = new juce::DynamicObject();
        n->setProperty ("pitch", note.pitch);
        n->setProperty ("start", note.start);
        n->setProperty ("length", note.length);
        n->setProperty ("velocity", note.velocity);

        if (note.lyric.isNotEmpty())
            n->setProperty ("lyric", note.lyric);

        const auto& e = note.expression;
        const std::pair<const char*, float> fields[] { { "vibratoDepth", e.vibratoDepth }, { "vibratoRate", e.vibratoRate },
                                                       { "vibratoDelay", e.vibratoDelay }, { "glide", e.glide } };
        for (const auto& [name, value] : fields)
            if (value >= 0)
                n->setProperty (name, value);

        writeSoundEdits (note.sounds, *n);

        notes.add (juce::var (n));
    }

    object.setProperty ("notes", notes);

    auto curves = new juce::DynamicObject();
    for (int p = 0; p < (int) Param::count; ++p)
    {
        const auto& curve = score.curves[(size_t) p];
        if (curve.empty())
            continue;

        juce::Array<juce::var> flat;
        for (const auto& [beat, value] : curve)
        {
            flat.add (beat);
            flat.add (value);
        }

        curves->setProperty (paramName ((Param) p), flat);
    }

    if (curves->getProperties().isEmpty())
    {
        object.removeProperty ("curves");
        delete curves;
    }
    else
    {
        object.setProperty ("curves", juce::var (curves));
    }

    object.setProperty ("expression", score.strength);
}

Score readJson (const juce::var& object)
{
    Score score;

    if (const auto* notes = object["notes"].getArray())
    {
        for (const auto& n : *notes)
        {
            if (! n.isObject())
                continue;

            ScoreNote note;
            note.pitch = (int) number (n, "pitch", 60);
            note.start = number (n, "start", -1);
            note.length = number (n, "length", 0);
            note.velocity = (int) number (n, "velocity", 100);
            note.lyric = n["lyric"].isString() ? n["lyric"].toString() : juce::String();
            note.expression = { (float) number (n, "vibratoDepth", -1), (float) number (n, "vibratoRate", -1),
                                (float) number (n, "vibratoDelay", -1), (float) number (n, "glide", -1) };
            note.sounds = readSoundEdits (n);
            score.notes.push_back (note);
        }
    }

    if (auto* curves = object["curves"].getDynamicObject())
    {
        for (const auto& [name, flat] : curves->getProperties())
        {
            const auto p = paramNamed (name.toString());
            const auto* values = flat.getArray();
            if (! p || values == nullptr)
                continue;

            auto& curve = score.curves[(size_t) *p];
            for (int i = 0; i + 1 < values->size(); i += 2)
            {
                const auto& beat = values->getReference (i);
                const auto& value = values->getReference (i + 1);
                if ((beat.isDouble() || beat.isInt() || beat.isInt64()) && (value.isDouble() || value.isInt() || value.isInt64()))
                    curve.emplace_back ((double) beat, (float) (double) value);
            }
        }
    }

    score.strength = (float) number (object, "expression", 1.0);
    return tidied (std::move (score));
}

std::vector<VocalNote> notesInSeconds (const Score& score, const TempoMap& tempo)
{
    std::vector<VocalNote> notes;
    notes.reserve (score.notes.size());

    for (size_t i = 0; i < score.notes.size(); ++i)
    {
        const auto& n = score.notes[i];
        VocalNote v;
        v.start = tempo.secondsAt (n.start);
        v.end = tempo.secondsAt (n.end());
        v.pitch = n.pitch;
        v.lyric = n.lyric.isNotEmpty() ? n.lyric : juce::String (defaultLyric);
        v.velocity = (float) n.velocity / 100.0f;
        v.expression = n.expression;
        v.source = (int) i;
        v.sounds = n.sounds.forLyric (n.lyric);
        notes.push_back (std::move (v));
    }

    return notes;
}

Expression expressionInSeconds (const Score& score, const TempoMap& tempo)
{
    Expression expression;
    expression.strength = score.strength;
    const auto& changes = tempo.getChanges();

    for (size_t p = 0; p < score.curves.size(); ++p)
    {
        const auto& curve = score.curves[p];

        // A curve that is 0 everywhere is no curve (keeps it out of the render keys).
        if (std::all_of (curve.begin(), curve.end(), [] (const auto& pt) { return pt.second == 0.0f; }))
            continue;

        auto& points = expression.curves[p].points;

        for (size_t i = 0; i < curve.size(); ++i)
        {
            const auto& [b, value] = curve[i];
            points.emplace_back (tempo.secondsAt (b), value);

            // A line between two points is straight in beats; in seconds it bends where the
            // tempo changes, so it gets a point there too.
            if (i + 1 < curve.size())
            {
                const auto& [nextBeat, nextValue] = curve[i + 1];

                for (const auto& c : changes)
                    if (c.beat > b && c.beat < nextBeat)
                        points.emplace_back (tempo.secondsAt (c.beat),
                                             value + (nextValue - value) * (float) ((c.beat - b) / (nextBeat - b)));
            }
        }
    }

    return expression;
}

std::vector<VocalNote> notesInSeconds (const Score& score, double bpm)
{
    return bpm > 0 ? notesInSeconds (score, TempoMap (bpm)) : std::vector<VocalNote>();
}

Expression expressionInSeconds (const Score& score, double bpm)
{
    if (bpm > 0)
        return expressionInSeconds (score, TempoMap (bpm));

    Expression expression;
    expression.strength = score.strength;
    return expression;
}

//==============================================================================
namespace
{
    /** A lyric meta event's text, without karaoke marks. */
    juce::String lyricText (const juce::MidiMessage& m)
    {
        auto text = decodeVoicebankText (m.getMetaEventData(), (size_t) m.getMetaEventLength());
        text = text.removeCharacters ("/\\\r\n").trim();

        // "hel-" "lo": a hyphen joins a word's syllables; the note sings the syllable.
        if (text.length() > 1 && text.endsWithChar ('-'))
            text = text.dropLastCharacters (1).trim();

        return text;
    }
}

Score readMidiFile (const juce::MidiFile& file, juce::String& error)
{
    const auto ticksPerBeat = (double) file.getTimeFormat();
    if (ticksPerBeat <= 0)
    {
        error = "This MIDI file counts time in SMPTE frames, not beats; Label can't read it.";
        return {};
    }

    // Which track: the most notes among those with lyrics (a vocal part), else the most notes.
    const juce::MidiMessageSequence* best = nullptr;
    int bestNotes = 0;
    bool bestHasLyrics = false;

    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        const auto* track = file.getTrack (t);
        int notes = 0;
        bool lyrics = false;

        for (const auto* e : *track)
        {
            notes += e->message.isNoteOn() ? 1 : 0;
            lyrics = lyrics || (e->message.isMetaEvent() && e->message.getMetaEventType() == 5);
        }

        if (notes > 0 && ((lyrics && ! bestHasLyrics) || (lyrics == bestHasLyrics && notes > bestNotes)))
        {
            best = track;
            bestNotes = notes;
            bestHasLyrics = lyrics;
        }
    }

    if (best == nullptr)
    {
        error = "This MIDI file has no notes.";
        return {};
    }

    auto score = readMidiTrack (*best, ticksPerBeat);

    if (score.notes.empty())
        error = "This MIDI file has no notes.";

    return score;
}

Score readMidiTrack (const juce::MidiMessageSequence& track, double ticksPerBeat)
{
    juce::MidiMessageSequence sequence (track);
    sequence.updateMatchedPairs();

    Score score;
    std::vector<std::pair<double, juce::String>> lyrics; // beat, text

    for (const auto* e : sequence)
    {
        const auto& m = e->message;
        const auto beat = m.getTimeStamp() / ticksPerBeat;

        if (m.isNoteOn())
        {
            ScoreNote note;
            note.start = beat;
            note.length = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() / ticksPerBeat - beat : 1.0;
            note.pitch = m.getNoteNumber();
            note.velocity = m.getVelocity();
            score.notes.push_back (note);
        }
        else if (m.isMetaEvent() && m.getMetaEventType() == 5)
        {
            if (auto text = lyricText (m); text.isNotEmpty())
                lyrics.emplace_back (beat, text);
        }
    }

    score = tidied (std::move (score));

    // Each lyric to the note starting nearest it (within a 32nd note) that has none yet.
    for (const auto& [beat, text] : lyrics)
    {
        ScoreNote* nearest = nullptr;
        for (auto& note : score.notes)
            if (note.lyric.isEmpty() && std::abs (note.start - beat) <= 0.125
                && (nearest == nullptr || std::abs (note.start - beat) < std::abs (nearest->start - beat)))
                nearest = &note;

        if (nearest != nullptr)
            nearest->lyric = text;
    }

    return score;
}

juce::String languageCode (const juce::String& language)
{
    const auto code = language.trim();
    const auto letter = juce::CharacterFunctions::isLetter (code[0]) && code[0] < 128;
    const auto valid = letter && code.length() <= 16
                       && code.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_");
    return valid ? code : juce::String ("ja");
}

juce::StringArray splitLyrics (const juce::String& text, const juce::String& language)
{
    if (language == "en")
        return english::splitLyrics (text);
    if (language == "ja")
        return kana::splitLyrics (text);

    juce::StringArray syllables;
    for (const auto& word : juce::StringArray::fromTokens (text, juce::String::fromUTF8 (" \t\r\n\xe3\x80\x80"), {}))
    {
        juce::String typed;
        for (auto p = word.getCharPointer(); ! p.isEmpty(); ++p)
        {
            if (*p >= 0x4e00 && *p <= 0x9fff)
            {
                if (typed.isNotEmpty())
                    syllables.add (std::exchange (typed, {}));
                syllables.add (juce::String::charToString (*p));
            }
            else
            {
                typed += juce::String::charToString (*p);
            }
        }
        if (typed.isNotEmpty())
            syllables.add (typed);
    }
    return syllables;
}

LyricResult applyLyrics (Score& score, const juce::StringArray& syllables, const LyricTarget& target)
{
    // The target notes in time order (notes are kept sorted by start, so index order is time order
    // except for notes listed out of order).
    std::vector<int> targets;
    const auto count = (int) score.notes.size();

    if (! target.indices.empty())
    {
        for (const auto i : target.indices)
            if (i >= 0 && i < count && std::find (targets.begin(), targets.end(), i) == targets.end())
                targets.push_back (i);
    }
    else
    {
        for (int i = juce::jmax (0, target.from); i < count; ++i)
            targets.push_back (i);
    }

    std::stable_sort (targets.begin(), targets.end(), [&] (int a, int b)
    {
        return score.notes[(size_t) a].start < score.notes[(size_t) b].start;
    });

    LyricResult result;
    result.assigned = juce::jmin ((int) targets.size(), syllables.size());

    for (int i = 0; i < result.assigned; ++i)
        score.notes[(size_t) targets[(size_t) i]].lyric = syllables[i];

    if (target.create && syllables.size() > result.assigned)
    {
        // After the note that ends last, each as long as and at the pitch of the last target
        // (a pasted verse lays itself out, ready to be shaped).
        const ScoreNote* latest = nullptr;
        for (const auto& n : score.notes)
            if (latest == nullptr || n.end() > latest->end())
                latest = &n;

        const auto* model = targets.empty() ? latest : &score.notes[(size_t) targets.back()];
        const auto length = model != nullptr ? model->length : 1.0;
        const auto pitch = model != nullptr ? model->pitch : 60;
        auto start = latest != nullptr ? latest->end() : 0.0;

        std::vector<ScoreNote> added;
        for (int i = result.assigned; i < syllables.size(); ++i, start += length)
        {
            ScoreNote n;
            n.start = start;
            n.length = length;
            n.pitch = pitch;
            n.lyric = syllables[i];
            added.push_back (n);
        }

        result.created = (int) added.size();
        score.notes.insert (score.notes.end(), added.begin(), added.end());
    }

    result.unused = syllables.size() - result.assigned - result.created;
    return result;
}

void applyLyrics (Score& score, const juce::String& text, const juce::String& language)
{
    applyLyrics (score, splitLyrics (text, language), LyricTarget {});
}

LinePlan planLyricLine (const juce::StringArray& syllables, int count)
{
    LinePlan plan;

    for (int i = 0; i < count; ++i)
        plan.lyrics.add (i < syllables.size() ? syllables[i] : juce::String ("+"));

    for (int i = count; i < syllables.size(); ++i)
        plan.split.add (syllables[i]);

    return plan;
}

} // namespace label::vocal
