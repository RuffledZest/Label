#include "vocal/core/ScoreImport.h"
#include "vocal/diffsinger/Yaml.h"
#include "vocal/utau/Kana.h"
#include "vocal/utau/TextEncoding.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <tuple>

namespace label::vocal
{

namespace
{
    constexpr juce::int64 maxFileBytes = 32 * 1024 * 1024;

    /** Tempos sorted, the first at beat 0, valid ones only (a later one at the same beat wins). */
    std::vector<std::pair<double, double>> tidyTempos (std::vector<std::pair<double, double>> in, double fallback)
    {
        in.erase (std::remove_if (in.begin(), in.end(), [] (const auto& t)
        {
            return ! std::isfinite (t.first) || ! std::isfinite (t.second) || t.first < 0 || t.second < 10 || t.second > 1000;
        }), in.end());

        std::stable_sort (in.begin(), in.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

        std::vector<std::pair<double, double>> out { { 0.0, fallback } };
        for (const auto& [beat, bpm] : in)
        {
            if (beat <= out.back().first + 1.0e-9)
                out.back().second = bpm;
            else if (std::abs (bpm - out.back().second) > 1.0e-6)
                out.emplace_back (beat, bpm);
        }
        return out;
    }

    bool hasKana (const juce::String& s)
    {
        for (auto p = s.getCharPointer(); ! p.isEmpty(); ++p)
            if (*p >= 0x3040 && *p <= 0x30FF)
                return true;
        return false;
    }

    void sortNotes (std::vector<ScoreNote>& notes)
    {
        std::stable_sort (notes.begin(), notes.end(), [] (const ScoreNote& a, const ScoreNote& b) { return a.start < b.start; });
    }

    /** UST and USTX vibrato as Label's: depth in cents, period in ms, length as the share of the
        note (from its end) that vibrates. Nothing (automatic) when there's none. */
    NoteExpression vibratoFrom (double lengthPercent, double periodMs, double depthCents, double noteSeconds)
    {
        NoteExpression e;
        if (lengthPercent > 0 && periodMs > 0 && depthCents > 0 && noteSeconds > 0)
        {
            e.vibratoDepth = (float) juce::jlimit (0.0, 2.0, depthCents / 100.0);
            e.vibratoRate = (float) juce::jlimit (0.5, 15.0, 1000.0 / periodMs);
            e.vibratoDelay = (float) juce::jmax (0.0, noteSeconds * (1.0 - juce::jmin (100.0, lengthPercent) / 100.0));
        }
        return e;
    }
}

double ImportedSong::secondsAt (double beat) const
{
    double seconds = 0, at = 0, bpm = tempos.empty() ? 120.0 : tempos.front().second;
    for (size_t i = 1; i < tempos.size() && tempos[i].first < beat; ++i)
    {
        seconds += (tempos[i].first - at) * 60.0 / bpm;
        at = tempos[i].first;
        bpm = tempos[i].second;
    }
    return seconds + (beat - at) * 60.0 / bpm;
}

double ImportedSong::beatAt (double seconds) const
{
    double at = 0, atSeconds = 0, bpm = tempos.empty() ? 120.0 : tempos.front().second;
    for (size_t i = 1; i < tempos.size(); ++i)
    {
        const auto next = atSeconds + (tempos[i].first - at) * 60.0 / bpm;
        if (next > seconds)
            break;
        atSeconds = next;
        at = tempos[i].first;
        bpm = tempos[i].second;
    }
    return at + (seconds - atSeconds) * bpm / 60.0;
}

//==============================================================================
namespace
{
    /** A bend point: ms from its note's start, tenths of a semitone from the note, and the shape
        of the segment that starts here. */
    struct BendPoint
    {
        double ms = 0, tenths = 0;
        juce::String shape;
    };

    std::vector<double> numbersIn (const juce::String& list, const char* separators)
    {
        std::vector<double> values;
        for (const auto& s : juce::StringArray::fromTokens (list, separators, ""))
            values.push_back (s.trim().getDoubleValue());   // an empty one is 0, as UTAU writes them
        return values;
    }

    /** 0..1 along a segment, eased by its shape (PBM: s straight, r eases out, j eases in, empty
        eases in and out). */
    double eased (double f, const juce::String& shape)
    {
        constexpr auto pi = juce::MathConstants<double>::pi;
        if (shape == "s") return f;
        if (shape == "r") return std::sin (f * pi / 2.0);
        if (shape == "j") return 1.0 - std::cos (f * pi / 2.0);
        return (1.0 - std::cos (f * pi)) / 2.0;
    }

    /** A note's bend as points (empty: it has none). */
    std::vector<BendPoint> bendPoints (const UstBend& bend, const ScoreNote* previous, const ScoreNote& note)
    {
        if (bend.pbs.trim().isEmpty())
            return {};

        const auto first = numbersIn (bend.pbs, bend.pbs.containsChar (';') ? ";" : ",");
        std::vector<BendPoint> points { { first.empty() ? 0.0 : first[0], first.size() > 1 ? first[1] : 0.0, {} } };

        // A note right after another (no rest) starts its bend at that note's pitch.
        if (previous != nullptr && std::abs (previous->end() - note.start) < 1.0e-6)
            points[0].tenths = (previous->pitch - note.pitch) * 10.0;

        const auto widths = numbersIn (bend.pbw, ",");
        const auto heights = numbersIn (bend.pby, ",");
        auto ms = points[0].ms;
        for (size_t i = 0; i < widths.size(); ++i)
        {
            ms += widths[i];
            points.push_back ({ ms, i < heights.size() ? heights[i] : 0.0, {} });
        }

        // A first point alone isn't a bend (as OpenUtau reads it: the note keeps the plain line).
        if (points.size() < 2)
            return {};

        const auto shapes = juce::StringArray::fromTokens (bend.pbm, ",", "");
        for (int i = 0; i < shapes.size() && i < (int) points.size(); ++i)
            points[(size_t) i].shape = shapes[i].trim();

        return points;
    }

    /** Tenths of a semitone at `ms` from the note's start: held before the first point and
        after the last. */
    double bendAt (const std::vector<BendPoint>& points, double ms)
    {
        if (ms <= points.front().ms)
            return points.front().tenths;

        for (size_t i = 0; i + 1 < points.size(); ++i)
        {
            const auto& a = points[i];
            const auto& b = points[i + 1];
            if (ms <= b.ms)
                return b.ms > a.ms ? a.tenths + (b.tenths - a.tenths) * eased ((ms - a.ms) / (b.ms - a.ms), a.shape) : b.tenths;
        }

        return points.back().tenths;
    }
}

std::vector<std::pair<double, float>> pitchCurveFrom (const std::vector<ScoreNote>& notes, const std::vector<UstBend>& bends,
                                                      const ImportedSong& tempoMap)
{
    // Each bent note: its points, and the stretch of the song it covers (its own length, and
    // more where its points reach before or after it).
    struct Bent
    {
        size_t note;
        std::vector<BendPoint> points;
        double from, to, startSeconds;   // seconds
    };

    std::vector<Bent> bent;
    for (size_t i = 0; i < notes.size() && i < bends.size(); ++i)
    {
        auto points = bendPoints (bends[i], i > 0 ? &notes[i - 1] : nullptr, notes[i]);
        if (points.empty())
            continue;

        const auto start = tempoMap.secondsAt (notes[i].start);
        const auto end = tempoMap.secondsAt (notes[i].end());
        bent.push_back ({ i, points, std::min (start, start + points.front().ms / 1000.0),
                          std::max (end, start + points.back().ms / 1000.0), start });
    }

    if (bent.empty())
        return {};

    // Where to sample: every 10 ms across the bends, and either side of each note's edges (the
    // curve is relative to the note sounding, which steps there).
    std::vector<double> times;
    const auto from = std::min_element (bent.begin(), bent.end(), [] (auto& a, auto& b) { return a.from < b.from; })->from;
    const auto to = std::max_element (bent.begin(), bent.end(), [] (auto& a, auto& b) { return a.to < b.to; })->to;
    for (auto t = from; t < to; t += 0.01)
        times.push_back (t);
    times.push_back (to);
    for (const auto& n : notes)
        for (const auto edge : { tempoMap.secondsAt (n.start), tempoMap.secondsAt (n.end()) })
            if (edge > from && edge < to)
            {
                times.push_back (edge - 0.0005);
                times.push_back (edge + 0.0005);
            }
    std::sort (times.begin(), times.end());

    std::vector<std::pair<double, float>> curve;
    for (const auto t : times)
    {
        // The latest note whose bend covers this moment (a note's bend overrides the one before).
        const Bent* owner = nullptr;
        for (const auto& b : bent)
            if (t >= b.from && t <= b.to)
                owner = &b;

        const auto beat = tempoMap.beatAt (t);
        if (owner == nullptr)
        {
            curve.emplace_back (beat, 0.0f);
            continue;
        }

        // Cents from the flat line of the note sounding now (in a rest: the bent note's own).
        const auto absolute = notes[owner->note].pitch * 100.0 + 10.0 * bendAt (owner->points, (t - owner->startSeconds) * 1000.0);
        auto sounding = notes[owner->note].pitch;
        for (const auto& n : notes)
            if (beat >= n.start && beat < n.end())
                sounding = n.pitch;

        curve.emplace_back (beat, (float) (absolute - sounding * 100.0));
    }

    // Drop points a straight line between their neighbours already gives (within half a cent).
    std::vector<std::pair<double, float>> kept;
    for (size_t i = 0; i < curve.size(); ++i)
    {
        if (! kept.empty() && i + 1 < curve.size())
        {
            const auto& a = kept.back();
            const auto& c = curve[i + 1];
            const auto f = c.first > a.first ? (curve[i].first - a.first) / (c.first - a.first) : 0.0;
            if (std::abs (a.second + (c.second - a.second) * f - curve[i].second) < 0.5)
                continue;
        }
        kept.push_back (curve[i]);
    }
    return kept;
}

bool isSongFile (const juce::File& f)
{
    return f.hasFileExtension ("mid;midi;ust;ustx");
}

juce::String importedLyric (const juce::String& raw)
{
    auto lyric = raw.trim();

    if (kana::isRest (lyric))
        return {};

    // OpenUtau's extensions: "+", "+~" (keep the vowel), "+*" (a new breath on it).
    if (lyric.startsWithChar ('+'))
        return "+";

    // A VCV lyric names the vowel before it: "a か", "- か", "* か".
    if (const auto space = lyric.indexOfChar (' '); space > 0 && space <= 2)
    {
        const auto before = lyric.substring (0, space);
        if (before.containsOnly ("aiueonN-*") && lyric.substring (space + 1).trim().isNotEmpty())
            lyric = lyric.substring (space + 1).trim();
    }

    return lyric;
}

juce::String guessLanguage (const std::vector<ScoreNote>& notes)
{
    int japanese = 0, other = 0;
    for (const auto& n : notes)
    {
        const auto& l = n.lyric;
        if (l.isEmpty() || kana::isExtension (l) || kana::isRest (l))
            continue;
        if (hasKana (l) || kana::toHiragana (l) != l)
            ++japanese;
        else if (l.containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"))
            ++other;
    }

    if (japanese == 0 && other == 0)
        return {};
    return other > japanese ? "en" : "ja";
}

namespace
{
    /** General MIDI has more drums than Label's kit (notes 36-51): its second kick and cymbals go
        to the kit's own; the rest (cowbell, congas, ...) stay on their notes. */
    int kitNote (int note)
    {
        switch (note)
        {
            case 35:                    return 36;
            case 52: case 55: case 57:  return 49;
            case 53: case 59:           return 51;
            default:                    return note;
        }
    }

    /** The drum hits (channel 10) of a MIDI track as a part of their own. */
    ImportedPart readDrums (const juce::MidiMessageSequence& track, double ticksPerBeat, int& unheard)
    {
        juce::MidiMessageSequence hits;
        for (const auto* e : track)
            if (e->message.isNoteOnOrOff() && e->message.getChannel() == 10)
            {
                auto m = e->message;
                m.setNoteNumber (kitNote (m.getNoteNumber()));
                hits.addEvent (m);
            }

        ImportedPart part;
        part.vocal = false;
        part.drums = true;
        part.notes = readMidiTrack (hits, ticksPerBeat).notes;
        for (const auto& note : part.notes)
            unheard += note.pitch < 36 || note.pitch > 51 ? 1 : 0;
        return part;
    }
}

//==============================================================================
namespace
{
    /** Whether a file has its whole song on one track, a channel for each instrument, as a type 0 file does.
        Not one that plays a single instrument on many channels (MPE, which says so with RPN 6). */
    bool isOneTrackSong (const juce::MidiFile& file)
    {
        int tracksWithNotes = 0;

        for (int t = 0; t < file.getNumTracks(); ++t)
        {
            bool notes = false;
            int rpnMsb = 127, rpnLsb = 127;

            for (const auto* e : *file.getTrack (t))
            {
                const auto& m = e->message;
                notes = notes || m.isNoteOn();
                if (! m.isController())
                    continue;
                if (m.getControllerNumber() == 101) rpnMsb = m.getControllerValue();
                else if (m.getControllerNumber() == 100) rpnLsb = m.getControllerValue();
                else if (m.getControllerNumber() == 6 && rpnMsb == 0 && rpnLsb == 6 && m.getControllerValue() > 0) return false;
            }

            tracksWithNotes += notes ? 1 : 0;
        }

        return tracksWithNotes == 1;
    }
}

std::vector<ImportedSong::Meter> metersOnBeat (const ImportedSong& song, int numerator, int denominator, int maxNumerator,
                                               std::vector<ImportedSong::Meter>& leftOut)
{
    std::vector<ImportedSong::Meter> out;
    int fileBar = 1, fileN = song.numerator, fileD = song.denominator;
    double at = 0;                                      // quarter notes: where the file's change is
    int bar = 1, n = numerator;
    double barStart = 0;                                // where Label's latest change is

    for (const auto& m : song.meters)
    {
        at += (m.bar - fileBar) * fileN * 4.0 / fileD;
        fileBar = m.bar;
        fileN = m.numerator;
        fileD = m.denominator;

        // A bar of the same length on the song's beat: 6/8 is 3/4 in a song in 4.
        const auto beats = m.numerator * (double) denominator / m.denominator;
        const auto bars = (at - barStart) / (n * 4.0 / denominator);
        const auto whole = [] (double v) { return std::abs (v - std::round (v)) < 1.0e-6; };

        if (! whole (beats) || beats > maxNumerator || ! whole (bars))
        {
            leftOut.push_back (m);
            continue;
        }

        bar += (int) std::lround (bars);
        barStart = at;
        n = (int) std::lround (beats);
        out.push_back ({ bar, n, denominator });
    }

    return out;
}

ImportedSong readMidiSong (const juce::MidiFile& file, juce::String& error)
{
    ImportedSong song;
    song.format = "MIDI";

    const auto ticksPerBeat = (double) file.getTimeFormat();
    if (ticksPerBeat <= 0)
    {
        error = "This MIDI file counts time in SMPTE frames, not beats; Label can't read it.";
        return {};
    }

    std::vector<std::pair<double, double>> tempos;
    struct Signature { double quarters; int numerator, denominator; };
    std::vector<Signature> signatures;
    int unheardDrums = 0;
    const auto oneTrack = isOneTrackSong (file);

    // An instrument part with its notes and lanes.
    const auto addInstrument = [&] (const juce::MidiMessageSequence& events, const juce::String& name, const std::map<int, int>& notesByChannel)
    {
        ImportedPart part;
        part.name = name;
        part.vocal = false;
        part.notes = readMidiTrack (events, ticksPerBeat).notes;

        // Mod wheel, expression, sustain and the rest, and pitch bend: the clip's lanes. Only
        // the part's own channel (the one with most notes, not drums): a track that plays on
        // several channels (a type 0 file) would otherwise bend and sustain every part at once.
        int channel = 0, most = 0;
        for (const auto& [ch, count] : notesByChannel)
            if (ch != 10 && count > most)
                std::tie (channel, most) = std::make_pair (ch, count);

        // Left out: bank select (0, 32; no program change comes in), and the RPN/NRPN set-up
        // (6, 38, 96-101), which only works as messages in order, not as lanes. RPN 0 (the
        // pitch-bend range) is worth telling the user about.
        const auto isSetUp = [] (int cc) { return cc == 0 || cc == 32 || cc == 6 || cc == 38 || (cc >= 96 && cc <= 101); };
        int rpnMsb = 127, rpnLsb = 127;
        std::optional<int> bendRange;
        bool otherChannels = false;

        for (const auto* e : events)
        {
            const auto& m = e->message;
            const auto beat = m.getTimeStamp() / ticksPerBeat;

            if ((m.isController() || m.isPitchWheel()) && m.getChannel() != channel)
            {
                otherChannels = otherChannels || m.getChannel() != 10;
                continue;
            }

            if (m.isController())
            {
                const auto cc = m.getControllerNumber();
                if (cc == 101) rpnMsb = m.getControllerValue();
                else if (cc == 100) rpnLsb = m.getControllerValue();
                else if (cc == 6 && rpnMsb == 0 && rpnLsb == 0) bendRange = m.getControllerValue();

                if (cc < 120 && ! isSetUp (cc))
                    part.controllers["cc" + juce::String (cc)].emplace_back (beat, m.getControllerValue());
            }
            else if (m.isPitchWheel())
                part.controllers["pitchBend"].emplace_back (beat, m.getPitchWheelValue() - 8192);
        }

        if (otherChannels)
            song.warnings.add (part.name + ": it plays on several MIDI channels; only channel " + juce::String (channel)
                               + "'s controllers and pitch bend came in.");
        if (bendRange.has_value() && *bendRange != 2 && part.controllers.count ("pitchBend") > 0)
            song.warnings.add (part.name + ": the file sets a pitch-bend range of " + juce::String (*bendRange)
                               + " semitones; its bends play with the instrument's own range.");

        if (! part.notes.empty())
            song.parts.push_back (std::move (part));
    };

    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        const auto& track = *file.getTrack (t);
        juce::String name;
        bool lyrics = false;
        std::map<int, int> notesByChannel;

        for (const auto* e : track)
        {
            const auto& m = e->message;
            const auto beat = m.getTimeStamp() / ticksPerBeat;

            if (m.isTempoMetaEvent() && m.getTempoSecondsPerQuarterNote() > 0)
                tempos.emplace_back (beat, 60.0 / m.getTempoSecondsPerQuarterNote());
            else if (m.isTimeSignatureMetaEvent())
            {
                int n = 0, d = 0;
                m.getTimeSignatureInfo (n, d);
                signatures.push_back ({ beat, n, d });
            }
            else if (m.isTrackNameEvent() && name.isEmpty())
                name = decodeVoicebankText (m.getMetaEventData(), (size_t) m.getMetaEventLength()).trim();
            else if (m.isMetaEvent() && m.getMetaEventType() == 5)
                lyrics = true;
            else if (m.isNoteOn())
                ++notesByChannel[m.getChannel()];
        }

        if (notesByChannel.empty())
            continue;

        // General MIDI drums (channel 10) play the drum kit, on a track of their own when other
        // channels share the file's track (a type 0 file has only one).
        std::optional<ImportedPart> drums;
        juce::MidiMessageSequence pitched;
        if ((! lyrics || notesByChannel.size() > 1) && notesByChannel.count (10) > 0)
        {
            drums = readDrums (track, ticksPerBeat, unheardDrums);
            drums->name = name.isNotEmpty() && notesByChannel.size() == 1 ? name : juce::String ("Drums");
        }

        if (drums.has_value() && notesByChannel.size() == 1)
        {
            song.parts.push_back (std::move (*drums));
            continue;
        }

        for (const auto* e : track)
            if (! drums.has_value() || ! e->message.isNoteOnOrOff() || e->message.getChannel() != 10)
                pitched.addEvent (e->message);

        // A song on one track: a part for each channel, with its own notes, controllers and bend.
        const auto pitchedChannels = notesByChannel.size() - (drums.has_value() ? 1u : 0u);
        if (oneTrack && ! lyrics && pitchedChannels > 1)
        {
            for (const auto& [ch, count] : notesByChannel)
            {
                if (ch == 10)
                    continue;

                juce::MidiMessageSequence own;
                for (const auto* e : pitched)
                    if (e->message.getChannel() == ch)
                        own.addEvent (e->message);

                const auto number = juce::String (ch);
                addInstrument (own, name.isNotEmpty() ? name + " (channel " + number + ")" : "Channel " + number, { { ch, count } });
            }
            if (drums.has_value())
                song.parts.push_back (std::move (*drums));
            continue;
        }

        if (! lyrics)
        {
            addInstrument (pitched, name.isNotEmpty() ? name : "Track " + juce::String (t + 1), notesByChannel);
            if (drums.has_value())
                song.parts.push_back (std::move (*drums));
            continue;
        }

        ImportedPart part;
        part.name = name.isNotEmpty() ? name : juce::String ("Vocal");
        part.vocal = true;
        part.notes = readMidiTrack (pitched, ticksPerBeat).notes;
        part.language = guessLanguage (part.notes);
        if (! part.notes.empty())
            song.parts.push_back (std::move (part));
        if (drums.has_value())
            song.parts.push_back (std::move (*drums));
    }

    // Until a file's first tempo it plays at MIDI's own, 120. (One set a hair after the start is the start's.)
    std::stable_sort (tempos.begin(), tempos.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [beat, bpm] : tempos)
        if (beat < 1.0 / 16.0)
            beat = 0;
    song.tempos = tidyTempos (tempos, 120.0);

    // Time signatures, by quarter-note position: the first is the song's, later ones become
    // changes at the bar they start (one that isn't on a bar line is left out).
    std::stable_sort (signatures.begin(), signatures.end(), [] (const auto& a, const auto& b) { return a.quarters < b.quarters; });
    const auto valid = [] (int n, int d) { return n > 0 && n <= 32 && d > 0 && juce::isPowerOfTwo (d) && d <= 32; };
    double barStart = 0;
    int bar = 1, n = 4, d = 4;
    bool offBar = false;

    for (const auto& sig : signatures)
    {
        if (! valid (sig.numerator, sig.denominator))
            continue;

        // (With none at the start the song begins in MIDI's own, 4/4.)
        song.hasTimeSignature = true;
        if (sig.quarters <= 1.0e-6)
        {
            song.numerator = n = sig.numerator;
            song.denominator = d = sig.denominator;
            continue;
        }

        const auto barQuarters = n * 4.0 / d;
        const auto bars = (sig.quarters - barStart) / barQuarters;

        if (bars < 1 - 1.0e-6 || std::abs (bars - std::round (bars)) > 1.0e-3)
        {
            offBar = true;
            continue;
        }

        bar += (int) std::lround (bars);
        barStart = sig.quarters;
        n = sig.numerator;
        d = sig.denominator;
        song.meters.push_back ({ bar, n, d });
    }

    if (offBar)
        song.warnings.add ("A time signature change that doesn't start a bar was left out.");

    if (song.denominator <= 0 || ! juce::isPowerOfTwo (song.denominator) || song.numerator <= 0)
    {
        song.numerator = song.denominator = 4;
        song.hasTimeSignature = false;
        song.meters.clear();
    }

    if (unheardDrums > 0)
        song.warnings.add (juce::String (unheardDrums) + (unheardDrums == 1 ? " drum note is" : " drum notes are")
                           + " outside Label's drum kit (notes 36 to 51) and silent: percussion such as cowbells and shakers.");

    if (song.parts.empty())
        error = "This MIDI file has no notes.";

    return song;
}

//==============================================================================
ImportedSong readUst (const juce::String& text, juce::String& error)
{
    ImportedSong song;
    song.format = "UST";

    constexpr double ticksPerBeat = 480.0;
    ImportedPart part;
    part.name = "Vocal";
    std::vector<std::pair<double, double>> tempos;
    double songBpm = 120.0;
    bool sawNote = false;

    // Sections: [#SETTING], then [#0000], [#0001]... one per note or rest, back to back.
    std::map<juce::String, juce::String> fields;
    juce::String section;
    double position = 0; // ticks
    std::vector<UstBend> bends;   // one per note in part.notes
    bool mode1Bends = false;

    const auto finishSection = [&]
    {
        if (section == "SETTING")
        {
            if (fields.count ("Tempo")) songBpm = fields["Tempo"].getDoubleValue();
            if (fields.count ("VoiceDir")) part.voice = fields["VoiceDir"].trim();
            if (fields.count ("ProjectName") && fields["ProjectName"].trim().isNotEmpty()) part.name = fields["ProjectName"].trim();
        }
        else if (section.containsOnly ("0123456789") && section.isNotEmpty())
        {
            sawNote = true;
            const auto length = fields.count ("Length") ? fields["Length"].getDoubleValue() : 0.0;

            if (fields.count ("Tempo") && fields["Tempo"].trim().isNotEmpty())
                tempos.emplace_back (position / ticksPerBeat, fields["Tempo"].getDoubleValue());

            const auto lyric = importedLyric (fields.count ("Lyric") ? fields["Lyric"] : juce::String());

            if (lyric.isNotEmpty() && length > 0 && fields.count ("NoteNum"))
            {
                ScoreNote n;
                n.start = position / ticksPerBeat;
                n.length = length / ticksPerBeat;
                n.pitch = juce::jlimit (0, 127, fields["NoteNum"].getIntValue());
                n.lyric = lyric;

                // Intensity is the note's loudness (100 = as recorded).
                if (fields.count ("Intensity") && fields["Intensity"].trim().isNotEmpty())
                    n.velocity = juce::jlimit (1, 127, (int) std::round (fields["Intensity"].getDoubleValue()));

                // VBR: length %, period ms, depth cents, ... (seconds filled in below).
                if (fields.count ("VBR"))
                {
                    const auto v = juce::StringArray::fromTokens (fields["VBR"], ",", "");
                    if (v.size() >= 3)
                        n.expression = vibratoFrom (v[0].getDoubleValue(), v[1].getDoubleValue(), v[2].getDoubleValue(), 1.0);
                }

                part.notes.push_back (n);

                // Mode2 pitch bends, read once the tempo is known (pitchCurveFrom).
                const auto field = [&fields] (const char* name) { return fields.count (name) ? fields[name] : juce::String(); };
                bends.push_back ({ field ("PBS"), field ("PBW"), field ("PBY"), field ("PBM") });
                mode1Bends = mode1Bends || (fields.count ("PitchBend") && ! fields.count ("PBS"));
            }

            position += juce::jmax (0.0, length);
        }

        fields.clear();
    };

    for (const auto& raw : juce::StringArray::fromLines (text))
    {
        const auto line = raw.trim();
        if (line.startsWith ("[#") && line.endsWithChar (']'))
        {
            finishSection();
            section = line.substring (2, line.length() - 1);
            if (section == "TRACKEND")
                break;
            continue;
        }

        if (const auto eq = line.indexOfChar ('='); eq > 0)
            fields[line.substring (0, eq).trim()] = line.substring (eq + 1);
    }
    finishSection();

    if (! sawNote)
    {
        error = "This isn't a UTAU song (UST) Label can read: it has no notes.";
        return {};
    }

    song.tempos = tidyTempos (tempos, songBpm);

    // Vibrato delays are in seconds: now that the tempo is known.
    for (auto& n : part.notes)
        if (n.expression.vibratoDelay >= 0)
        {
            const auto seconds = song.secondsAt (n.end()) - song.secondsAt (n.start);
            n.expression.vibratoDelay = (float) (seconds * n.expression.vibratoDelay);
        }

    part.language = guessLanguage (part.notes);
    if (part.notes.empty())
    {
        error = "This UTAU song (UST) has only rests.";
        return {};
    }

    part.pitchCurve = pitchCurveFrom (part.notes, bends, song);
    if (! part.pitchCurve.empty())
        song.warnings.add ("Its pitch bends came in as the Vocal Editor's pitch curve, with automatic pitch off on the track so "
                           "they sing as drawn (turn it back up in the Vocal Editor's Track panel).");
    if (mode1Bends)
        song.warnings.add ("UTAU's older pitch bends (Mode1) were left out; Label's automatic pitch sings instead.");

    song.parts.push_back (std::move (part));
    return song;
}

//==============================================================================
ImportedSong readUstx (const juce::String& text, juce::String& error)
{
    ImportedSong song;
    song.format = "USTX";

    yaml::Node root;
    try
    {
        root = yaml::parse (text.toStdString(), "USTX");
    }
    catch (const yaml::Error& e)
    {
        error = "This OpenUtau song (USTX) couldn't be read: " + juce::String::fromUTF8 (e.what());
        return {};
    }

    if (! root.isMap())
    {
        error = "This isn't an OpenUtau song (USTX).";
        return {};
    }

    try
    {
        const auto resolution = root.number ("resolution").value_or (480.0);
        if (resolution <= 0)
        {
            error = "This OpenUtau song (USTX) has no time resolution.";
            return {};
        }

        const auto text8 = [] (const yaml::Node& n, const char* key) { return juce::String::fromUTF8 (n.text (key).value_or ("").c_str()); };

        // Tempos: a list (newer files) or one "bpm" (older ones).
        std::vector<std::pair<double, double>> tempos;
        if (const auto* list = root.find ("tempos"); list != nullptr && list->isSequence())
            for (const auto& t : list->items)
                if (t.isMap())
                    tempos.emplace_back (t.number ("position").value_or (0.0) / resolution, t.number ("bpm").value_or (0.0));
        song.tempos = tidyTempos (tempos, tempos.empty() ? root.number ("bpm").value_or (120.0) : tempos.front().second);

        if (const auto* sigs = root.find ("time_signatures"); sigs != nullptr && sigs->isSequence() && ! sigs->items.empty() && sigs->items.front().isMap())
        {
            song.numerator = (int) sigs->items.front().integer ("beat_per_bar").value_or (4);
            song.denominator = (int) sigs->items.front().integer ("beat_unit").value_or (4);
            song.hasTimeSignature = true;

            // Later ones at their bars (OpenUtau counts bars from 0).
            for (size_t i = 1; i < sigs->items.size(); ++i)
                if (const auto& s = sigs->items[i]; s.isMap())
                {
                    const auto bar = (int) s.integer ("bar_position").value_or (0) + 1;
                    if (bar > (song.meters.empty() ? 1 : song.meters.back().bar))
                        song.meters.push_back ({ bar, (int) s.integer ("beat_per_bar").value_or (4), (int) s.integer ("beat_unit").value_or (4) });
                }
        }
        else if (root.find ("beat_per_bar") != nullptr)
        {
            song.numerator = (int) root.integer ("beat_per_bar").value_or (4);
            song.denominator = (int) root.integer ("beat_unit").value_or (4);
            song.hasTimeSignature = true;
        }

        if (song.denominator <= 0 || ! juce::isPowerOfTwo (song.denominator) || song.numerator <= 0 || song.numerator > 32)
        {
            song.numerator = song.denominator = 4;
            song.hasTimeSignature = false;
        }

        // Tracks: who sings, and in what language (from the phonemizer's name).
        struct TrackInfo { juce::String name, singer, phonemizer; };
        std::vector<TrackInfo> tracks;
        if (const auto* list = root.find ("tracks"); list != nullptr && list->isSequence())
            for (const auto& t : list->items)
                if (t.isMap())
                    tracks.push_back ({ text8 (t, "track_name"), text8 (t, "singer"), text8 (t, "phonemizer") });

        // Parts: one clip each, on its track.
        std::map<int, ImportedPart> byTrack;
        int skippedWaves = 0;
        if (const auto* waves = root.find ("wave_parts"); waves != nullptr && waves->isSequence())
            skippedWaves = (int) waves->items.size();

        if (const auto* parts = root.find ("voice_parts"); parts != nullptr && parts->isSequence())
            for (const auto& p : parts->items)
            {
                if (! p.isMap())
                    continue;

                const auto trackNo = (int) p.integer ("track_no").value_or (0);
                const auto partStart = p.number ("position").value_or (0.0);
                auto& part = byTrack[trackNo];

                if (const auto* notes = p.find ("notes"); notes != nullptr && notes->isSequence())
                    for (const auto& n : notes->items)
                    {
                        if (! n.isMap())
                            continue;

                        const auto lyric = importedLyric (text8 (n, "lyric"));
                        const auto duration = n.number ("duration").value_or (0.0);
                        if (lyric.isEmpty() || duration <= 0)
                            continue;

                        ScoreNote note;
                        note.start = (partStart + n.number ("position").value_or (0.0)) / resolution;
                        note.length = duration / resolution;
                        note.pitch = juce::jlimit (0, 127, (int) n.integer ("tone").value_or (60));
                        note.lyric = lyric;

                        if (const auto* v = n.find ("vibrato"); v != nullptr && v->isMap())
                        {
                            const auto seconds = song.secondsAt (note.end()) - song.secondsAt (note.start);
                            note.expression = vibratoFrom (v->number ("length").value_or (0.0), v->number ("period").value_or (0.0),
                                                           v->number ("depth").value_or (0.0), seconds);
                        }

                        part.notes.push_back (note);
                    }
            }

        for (auto& [trackNo, part] : byTrack)
        {
            if (part.notes.empty())
                continue;

            sortNotes (part.notes);
            const auto info = trackNo >= 0 && trackNo < (int) tracks.size() ? tracks[(size_t) trackNo] : TrackInfo {};
            part.name = info.name.isNotEmpty() ? info.name : "Vocal " + juce::String (trackNo + 1);
            part.voice = info.singer;

            const auto p = info.phonemizer.toLowerCase();
            part.language = p.contains ("arpasing") || p.contains ("english") || p.contains ("enxsampa") || p.contains (".en")
                              || p.contains ("envccv") || p.contains ("en ")
                            ? juce::String ("en") : guessLanguage (part.notes);

            song.parts.push_back (std::move (part));
        }

        if (skippedWaves > 0)
            song.warnings.add ("Audio parts were left out (" + juce::String (skippedWaves) + "): import their audio files on their own.");
    }
    catch (const yaml::Error& e)
    {
        error = "This OpenUtau song (USTX) couldn't be read: " + juce::String::fromUTF8 (e.what());
        return {};
    }

    if (song.parts.empty())
        error = "This OpenUtau song (USTX) has no notes.";

    return song;
}

//==============================================================================
ImportedSong importSong (const juce::File& file, juce::String& error)
{
    if (! file.existsAsFile())
    {
        error = file.getFileName() + " isn't there any more.";
        return {};
    }

    if (file.getSize() > maxFileBytes)
    {
        error = file.getFileName() + " is too big to be a song file.";
        return {};
    }

    if (file.hasFileExtension ("mid;midi"))
    {
        juce::FileInputStream in (file);
        juce::MidiFile midi;
        if (! in.openedOk() || ! midi.readFrom (in))
        {
            error = file.getFileName() + " isn't a MIDI file Label can read.";
            return {};
        }
        return readMidiSong (midi, error);
    }

    if (file.hasFileExtension ("ust"))
    {
        auto song = readUst (readVoicebankText (file), error);

        // UTAU's default project names say nothing: the file's name does.
        for (auto& part : song.parts)
            for (const auto* generic : { "\xe6\x96\xb0\xe8\xa6\x8f\xe3\x83\x97\xe3\x83\xad\xe3\x82\xb8\xe3\x82\xa7\xe3\x82\xaf\xe3\x83\x88" /* 新規プロジェクト */,
                                         "\xe7\x84\xa1\xe9\xa1\x8c" /* 無題 */, "New Project", "Untitled", "Vocal" })
                if (part.name.equalsIgnoreCase (juce::String::fromUTF8 (generic)))
                    part.name = file.getFileNameWithoutExtension().trim();

        return song;
    }

    if (file.hasFileExtension ("ustx"))
        return readUstx (readVoicebankText (file), error);

    error = file.getFileName() + " isn't a MIDI, UST or USTX file.";
    return {};
}

} // namespace label::vocal
