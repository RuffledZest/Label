#include "daw/Melody.h"
#include "daw/ClipContent.h"
#include "daw/ClipEdits.h"
#include "daw/PitchEdits.h"
#include "daw/Takes.h"

#include <cmath>

namespace label::melody
{

namespace
{
    /** Two pieces this close together (seconds) with the same key are one note that slid. */
    constexpr double touching = 0.02;

    constexpr int velocity = 100;
}

juce::String problemWith (const te::WaveAudioClip& clip)
{
    if (takes::folderIdOf (clip).isNotEmpty())
        return "A take folder can't be turned into notes. Flatten it first (in the Takes editor).";
    if (clip.getIsReversed())
        return "A reversed clip can't be turned into notes. Turn Reverse off first.";
    if (! te::AudioFile (clip.edit.engine, pitchedits::originalOf (clip)).isValid())
        return clip.getName() + " can't be turned into notes: its file is missing or can't be read.";
    return {};
}

double tuningOf (const std::vector<audiopitch::Note>& notes)
{
    // The average of the parts after the point, which go round (0.95 and 0.05 are close): as
    // directions on a circle, longer notes counting for more.
    double x = 0, y = 0, total = 0;
    for (const auto& note : notes)
    {
        const auto angle = juce::MathConstants<double>::twoPi * (note.pitch - std::floor (note.pitch));
        x += note.length * std::cos (angle);
        y += note.length * std::sin (angle);
        total += note.length;
    }
    if (total <= 0 || std::hypot (x, y) < 0.5 * total)
        return 0;
    return std::atan2 (y, x) / juce::MathConstants<double>::twoPi;
}

std::vector<audiopitch::Note> onKeys (const std::vector<audiopitch::Note>& notes)
{
    const auto tuning = tuningOf (notes);
    std::vector<audiopitch::Note> keys;
    for (auto note : notes)
    {
        note.pitch = juce::jlimit (0.0, 127.0, std::round (note.pitch - tuning));
        if (! keys.empty() && keys.back().pitch == note.pitch && note.start - (keys.back().start + keys.back().length) < touching)
            keys.back().length = note.start + note.length - keys.back().start;
        else
            keys.push_back (note);
    }
    return keys;
}

std::vector<audiopitch::Note> heardIn (const te::WaveAudioClip& clip, const std::vector<audiopitch::Note>& found)
{
    const ClipContent content (clip);
    const auto fileLength = te::AudioFile (clip.edit.engine, pitchedits::originalOf (clip)).getLength();
    const auto from = content.fileSecondsAt (content.start, fileLength), to = content.fileSecondsAt (content.start + content.pass, fileLength);
    const auto edits = pitchedits::editsOf (clip);

    std::vector<audiopitch::Note> heard;
    for (auto note : found)
    {
        const auto middle = note.start + 0.5 * note.length;
        for (const auto& edit : edits)
            if (middle >= edit.start && middle < edit.end)
                note.pitch += edit.semitones;
        note.pitch += clipstretch::pitchOf (clip);

        const auto end = juce::jmin (to, note.start + note.length);
        note.start = juce::jmax (from, note.start);
        note.length = end - note.start;
        if (note.length >= audiopitch::shortestNote)
            heard.push_back (note);
    }
    return heard;
}

te::MidiClip* write (te::WaveAudioClip& clip, const std::vector<audiopitch::Note>& notes, te::AudioTrack& track)
{
    if (notes.empty())
        return nullptr;

    auto midi = track.insertMIDIClip (clip.getName(), clip.getPosition().time, nullptr);
    if (midi == nullptr)
        return nullptr;

    const ClipContent content (clip);
    const auto& tempo = clip.edit.tempoSequence;
    const auto clipStart = tempo.toBeats (clip.getPosition().getStart());

    for (double pass = -content.phase; pass < content.length - 1.0e-6; pass += juce::jmax (0.01, content.pass))
        for (const auto& note : notes)
        {
            const auto start = juce::jmax (0.0, pass + content.of (note.start) - content.start);
            const auto end = juce::jmin (content.length, pass + content.of (note.start + note.length) - content.start);
            if (end <= start)
                continue;

            const auto first = tempo.toBeats (content.songTime (start)) - clipStart;
            const auto last = tempo.toBeats (content.songTime (end)) - clipStart;
            midi->getSequence().addNote ((int) note.pitch, tracktion::BeatPosition() + first,
                                         juce::jmax (tracktion::BeatDuration::fromBeats (0.01), last - first), velocity, 0, nullptr);
        }

    clipedits::setMuted (clip, true, &clip.edit.getUndoManager());
    return midi.get();
}

} // namespace label::melody
