#include "ai/Harness.h"

#include <algorithm>
#include <cmath>

namespace label::ai
{

namespace
{
    double secondsPerBeat (const juce::var& song)
    {
        const auto bpm = (double) song["bpm"];
        return bpm > 0 ? 60.0 / bpm : 0.5;
    }

    int beatsPerBarOf (const juce::var& song)
    {
        const auto& sig = song["timeSignature"];
        return sig.size() > 0 && (int) sig[0] > 0 ? (int) sig[0] : 4;
    }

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

    /** "bars 1–4", "bar 3" (the span a clip covers, counted from 1). */
    juce::String barsSpan (double startBeat, double lengthBeats, int perBar)
    {
        const auto first = (int) std::floor (startBeat / perBar + 1.0e-6) + 1;
        const auto last = (int) std::floor ((startBeat + lengthBeats) / perBar - 1.0e-6) + 1;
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

std::vector<music::Note> songNotes (const juce::var& song, bool includeVocals)
{
    std::vector<music::Note> out;
    const auto spb = secondsPerBeat (song);

    if (auto* tracks = song["tracks"].getArray())
        for (const auto& t : *tracks)
        {
            if (! includeVocals && t["kind"].toString() == "vocal")
                continue;
            if ((bool) t["mute"])
                continue;
            if (auto* clips = t["clips"].getArray())
                for (const auto& c : *clips)
                    if (auto* notes = c["notes"].getArray())
                    {
                        const auto clipStart = (double) c["start"] / spb;
                        const auto clipEnd = clipStart + (double) c["length"] / spb;
                        for (const auto& n : *notes)
                        {
                            const auto start = clipStart + (double) n["start"];
                            if (start >= clipEnd)
                                continue; // past the clip's end: not heard
                            out.push_back ({ (int) n["pitch"], start, std::min ((double) n["length"], clipEnd - start), (int) n["velocity"] });
                        }
                    }
        }

    return out;
}

juce::String describeContext (const juce::var& song, const Focus& focus)
{
    const auto spb = secondsPerBeat (song);
    const auto perBar = beatsPerBarOf (song);
    const auto& sig = song["timeSignature"];
    juce::StringArray lines;

    // ---- The song ------------------------------------------------------------------------------
    const auto lengthBeats = (double) song["end"] / spb;
    const auto bars = std::max (1, (int) std::ceil (lengthBeats / perBar - 1.0e-6));
    lines.add ("Song: " + number ((double) song["bpm"]) + " BPM, " + juce::String ((int) sig[0]) + "/" + juce::String ((int) sig[1])
               + ", " + juce::String (bars) + " bars.");

    // Tempo changes along the song (Vocal Pro step 6). The tools' bar and beat numbers still count
    // at the starting tempo, so say where it changes.
    if (const auto* tempos = song["tempos"].getArray(); tempos != nullptr && tempos->size() > 1)
    {
        juce::StringArray changes;

        for (int i = 1; i < tempos->size(); ++i)
        {
            const auto beat = (double) (*tempos)[i]["beat"];
            changes.add ("bar " + juce::String ((int) std::floor (beat / perBar + 1.0e-6) + 1) + " beat "
                         + number (std::fmod (beat, (double) perBar) + 1.0) + ": " + number ((double) (*tempos)[i]["bpm"]) + " BPM");
        }

        lines.add ("Tempo changes: " + changes.joinIntoString ("; ") + ". (Bar and beat numbers in tools count at the starting tempo.)");
    }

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
                const auto c = music::chordIn (harmony, b * perBar, (b + 1) * perBar);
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
                line << ", voice " << (voice.isNotEmpty() ? voice : juce::String ("none chosen")) << ", sings " << (vocal["language"].toString() == "en" ? "English" : "Japanese");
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
                    const auto startBeat = (double) c["start"] / spb;
                    const auto lengthBeatsClip = (double) c["length"] / spb;
                    juce::String cl = "      clip \"" + c["name"].toString() + "\" [" + c["id"].toString() + "] " + c["kind"].toString()
                                    + ", " + barsSpan (startBeat, lengthBeatsClip, perBar)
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
        lines.add ("Playhead: " + barOf ((double) song["position"] / spb, perBar) + ".");
    if (const auto& range = song["range"]; range.isObject())
        lines.add ("Loop range: " + barOf ((double) range["start"] / spb, perBar) + " to " + barOf ((double) range["end"] / spb, perBar) + ".");

    if (focus.selectedClips.isEmpty() && focus.editorClip.isEmpty())
        lines.add ("Nothing is selected.");
    else if (! focus.selectedClips.isEmpty())
        lines.add ("Selected: " + juce::String (focus.selectedClips.size()) + " clip" + (focus.selectedClips.size() == 1 ? "" : "s")
                   + " (marked above). \"This\" or \"these\" most likely means them.");

    return lines.joinIntoString ("\n");
}

} // namespace label::ai
