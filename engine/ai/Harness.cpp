#include "ai/Harness.h"
#include "ai/SongTime.h"

#include <algorithm>
#include <cmath>

namespace label::ai
{

namespace
{
    juce::String number (double v)
    {
        const auto r = std::round (v * 100.0) / 100.0;
        if (std::abs (r - std::round (r)) < 1.0e-9)
            return juce::String ((int) std::round (r));
        auto text = juce::String (r, 2);                 // "2.50" -> "2.5"
        while (text.endsWithChar ('0'))
            text = text.dropLastCharacters (1);
        return text;
    }

    /** "bars 1–4", "bar 3" (the span a clip covers, counted from 1, on the song's meters). */
    juce::String barsSpan (double startBeat, double lengthBeats, const SongTime& time)
    {
        const auto first = time.barAt (startBeat + 1.0e-6);
        const auto last = std::max (first, time.barAt (startBeat + lengthBeats - 1.0e-6));
        return first >= last ? "bar " + juce::String (first) : "bars " + juce::String (first) + "-" + juce::String (last);
    }
}

Focus focusFrom (const juce::var& json)
{
    Focus f;
    if (auto* ids = json["selection"].getArray())
        for (const auto& id : *ids)
            f.selectedClips.add (id.toString());
    f.editorClip = json["editorClip"].toString();
    return f;
}

juce::String barOf (double beat, int perBar)
{
    const auto bar = (int) std::floor (beat / perBar + 1.0e-9) + 1;
    const auto rest = beat - (bar - 1) * perBar;
    return rest > 1.0e-6 ? "bar " + juce::String (bar) + ", beat " + number (rest + 1) : "bar " + juce::String (bar);
}

juce::String barOf (double beat, const SongTime& time)
{
    const auto bar = time.barAt (beat + 1.0e-9);
    const auto rest = beat - time.beatOfBar (bar);
    return rest > 1.0e-6 ? "bar " + juce::String (bar) + ", beat " + number (rest + 1) : "bar " + juce::String (bar);
}

bool playsDrums (const juce::var& track)
{
    // (Any of its plugins, not the first: an arpeggiator sits before the instrument.)
    const auto* plugins = track["plugins"].getArray();
    return plugins != nullptr
           && std::any_of (plugins->begin(), plugins->end(), [] (const juce::var& p) { return p["type"].toString() == "labelDrums"; });
}

std::vector<music::Note> songNotes (const juce::var& song, bool includeVocals)
{
    std::vector<music::Note> out;
    const SongTime time (song);

    if (auto* tracks = song["tracks"].getArray())
        for (const auto& t : *tracks)
        {
            if (! includeVocals && t["kind"].toString() == "vocal")
                continue;
            if ((bool) t["mute"])
                continue;
            if (playsDrums (t))
                continue;
            if (auto* clips = t["clips"].getArray())
                for (const auto& c : *clips)
                    if (auto* notes = c["notes"].getArray(); notes != nullptr && ! (bool) c["muted"])
                    {
                        const auto clipEnd = time.beatAt ((double) c["start"] + (double) c["length"]);
                        for (const auto& pass : passesOf (c, time)) // each repeat of one that repeats
                            for (const auto& n : *notes)
                            {
                                const auto own = (double) n["start"];
                                const auto start = pass.shift + own;
                                if (own < pass.from - 1.0e-9 || own >= pass.to - 1.0e-9 || start >= clipEnd)
                                    continue; // outside what the clip plays: not heard
                                out.push_back ({ (int) n["pitch"], start, std::min (std::min ((double) n["length"], pass.to - own), clipEnd - start), (int) n["velocity"] });
                            }
                    }
        }

    return out;
}

juce::String describeContext (const juce::var& song, const Focus& focus)
{
    const SongTime time (song);
    const auto& sig = song["timeSignature"];
    juce::StringArray lines;

    // ---- The song ------------------------------------------------------------------------------
    const auto lengthBeats = time.beatAt ((double) song["end"]);
    const auto bars = std::max (1, time.barAt (lengthBeats - 1.0e-6));
    lines.add ("Song: " + number (time.startBpm()) + " BPM" + (time.hasChanges() ? juce::String (" at the start") : juce::String()) + ", " + juce::String ((int) sig[0]) + "/" + juce::String ((int) sig[1])
               + ", " + juce::String (bars) + " bars.");

    // Tempo changes along the song (Vocal Pro step 6). Bars and beats in the tools follow them.
    if (time.hasChanges())
    {
        juce::StringArray changes;

        for (const auto& c : time.changes())
            if (c.beat > 0)
                changes.add (barOf (c.beat, time) + ": " + number (c.bpm) + " BPM");

        lines.add ("Tempo changes: " + changes.joinIntoString ("; ") + ".");
    }

    // Time-signature changes (arranging step 2): bars after them have that many beats.
    if (auto* meters = song["timeSignatures"].getArray(); meters != nullptr && meters->size() > 1)
    {
        juce::StringArray changes;

        for (int i = 1; i < meters->size(); ++i)
            changes.add ("bar " + juce::String ((int) (*meters)[i]["bar"]) + ": " + juce::String ((int) (*meters)[i]["numerator"])
                         + "/" + juce::String ((int) sig[1]));

        lines.add ("Time signature changes: " + changes.joinIntoString ("; ") + " (bars and beats in the tools follow them).");
    }

    // Markers (arranging step 3): the user's names for where sections start.
    if (auto* markerList = song["markers"].getArray(); markerList != nullptr && ! markerList->isEmpty())
    {
        juce::StringArray named;
        for (const auto& m : *markerList)
            named.add ("\"" + m["name"].toString() + "\" at " + barOf ((double) m["beat"], time));
        lines.add ("Markers: " + named.joinIntoString ("; ") + ".");
    }

    // The key the user chose for the song (the pitch view tunes recordings to it).
    if (const auto& chosen = song["key"]; chosen.isObject())
        lines.add ("Key the user chose for the song: " + music::songKeyName ((int) chosen["root"], chosen["scale"].toString()) + ".");

    const auto allNotes = songNotes (song, true);
    if (! allNotes.empty())
    {
        const auto key = music::detectKey (allNotes);
        lines.add ("Key (as Label hears the notes): " + key.name()
                   + (key.confidence >= 0.5 ? "" : key.confidence >= 0.2 ? " (fairly sure)" : " (unsure: few notes, or it moves)") + ".");

        // Chords by bar, from everything but the vocals (the harmony), when there is some.
        const auto harmony = songNotes (song, false);
        if (! harmony.empty())
        {
            juce::StringArray chords;
            for (int b = 0; b < std::min (bars, 64); ++b)
            {
                const auto c = music::chordIn (harmony, time.beatOfBar (b + 1), time.beatOfBar (b + 2));
                chords.add (juce::String (b + 1) + ":" + (c.isNotEmpty() ? c : "-"));
            }
            lines.add ("Chords by bar: " + chords.joinIntoString (" ") + (bars > 64 ? " ..." : ""));
        }
    }

    // ---- Tracks and clips ----------------------------------------------------------------------
    lines.add ("Tracks (top to bottom):");
    if (auto* tracks = song["tracks"].getArray())
    {
        if (tracks->isEmpty())
            lines.add ("  (none yet)");

        for (const auto& t : *tracks)
        {
            juce::String line = "  - \"" + t["name"].toString() + "\" [" + t["id"].toString() + "] " + t["kind"].toString();
            if (const auto& vocal = t["vocal"]; vocal.isObject())
            {
                const auto voice = vocal["voice"].isObject() ? vocal["voice"]["name"].toString() : vocal["voice"].toString();
                line << ", voice " << (voice.isNotEmpty() ? voice : juce::String ("none chosen")) << ", sings " << (vocal["language"].toString() == "en" ? juce::String ("English") : vocal["language"].toString() == "ja" ? juce::String ("Japanese") : vocal["language"].toString());
            }
            line << ", " << number ((double) t["volumeDb"]) << " dB";
            if (std::abs ((double) t["pan"]) > 0.005)
                line << ", pan " << number ((double) t["pan"]);
            if ((bool) t["mute"]) line << ", muted";
            if ((bool) t["solo"]) line << ", solo";

            juce::StringArray effects;
            if (auto* plugins = t["plugins"].getArray())
                for (const auto& p : *plugins)
                    effects.add (p["name"].toString() + " [" + p["id"].toString() + "]");
            if (! effects.isEmpty())
                line << "; plugins: " << effects.joinIntoString (", ");
            lines.add (line);

            if (auto* clips = t["clips"].getArray())
                for (const auto& c : *clips)
                {
                    const auto startBeat = time.beatAt ((double) c["start"]);
                    const auto lengthBeatsClip = time.beatsIn ((double) c["start"], (double) c["length"]);
                    juce::String cl = "      clip \"" + c["name"].toString() + "\" [" + c["id"].toString() + "] " + c["kind"].toString()
                                    + ", " + barsSpan (startBeat, lengthBeatsClip, time)
                                    + " (beat " + number (startBeat) + ", " + number (lengthBeatsClip) + " beats)";

                    if (auto* notes = c["notes"].getArray(); notes != nullptr && ! notes->isEmpty())
                    {
                        int low = 127, high = 0;
                        juce::StringArray lyrics;
                        for (const auto& n : *notes)
                        {
                            low = std::min (low, (int) n["pitch"]);
                            high = std::max (high, (int) n["pitch"]);
                            if (n["lyric"].isString() && lyrics.size() < 40)
                                lyrics.add (n["lyric"].toString());
                        }
                        cl << ", " << notes->size() << " notes " << music::noteName (low) << "-" << music::noteName (high);
                        if (! lyrics.isEmpty())
                            cl << ", lyrics \"" << lyrics.joinIntoString (" ") << (notes->size() > 40 ? " ..." : "") << "\"";
                    }
                    else if (c["kind"].toString() == "midi")
                    {
                        cl << ", empty";
                    }

                    if (focus.selectedClips.contains (c["id"].toString())) cl << "  <- selected";
                    if (focus.editorClip == c["id"].toString())            cl << "  <- open in the editor";
                    lines.add (cl);
                }
        }
    }

    juce::StringArray master;
    if (auto* plugins = song["master"]["plugins"].getArray())
        for (const auto& p : *plugins)
            master.add (p["name"].toString() + " [" + p["id"].toString() + "]");
    lines.add ("Master: " + number ((double) song["master"]["volumeDb"]) + " dB" + (master.isEmpty() ? juce::String() : "; plugins: " + master.joinIntoString (", ")));

    // ---- Where the user is ----------------------------------------------------------------------
    if (song.hasProperty ("position"))
        lines.add ("Playhead: " + barOf (time.beatAt ((double) song["position"]), time) + ".");
    if (const auto& range = song["range"]; range.isObject())
        lines.add ("Loop range: " + barOf (time.beatAt ((double) range["start"]), time) + " to " + barOf (time.beatAt ((double) range["end"]), time) + ".");

    if (focus.selectedClips.isEmpty() && focus.editorClip.isEmpty())
        lines.add ("Nothing is selected.");
    else if (! focus.selectedClips.isEmpty())
        lines.add ("Selected: " + juce::String (focus.selectedClips.size()) + " clip" + (focus.selectedClips.size() == 1 ? "" : "s")
                   + " (marked above). \"This\" or \"these\" most likely means them.");

    return lines.joinIntoString ("\n");
}

} // namespace label::ai
