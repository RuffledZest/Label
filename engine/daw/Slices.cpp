#include "daw/Slices.h"
#include "daw/ClipEdits.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Instruments.h"
#include "daw/Takes.h"
#include "daw/Tempo.h"
#include "daw/WarpMarkers.h"
#include "dsp/DrumSampler.h"

#include <algorithm>

namespace label::slices
{

namespace
{
    /** Shorter than this isn't a slice of its own. */
    constexpr double shortest = 0.03;

    /** Quieter than this before the first hit is silence. */
    constexpr float silent = 0.003f; // -50 dB

    /** Where moments of the clip's file are in its content, which counts in beats when it follows
        the tempo and in seconds otherwise (daw/ClipLoop). */
    struct Content
    {
        explicit Content (const te::WaveAudioClip& c)
            : clip (c), beats (cliploop::inBeats (c)), perSecond (beats ? cliptempo::bpmOf (c) / 60.0 * tempo::denominatorOf (c.edit) / 4.0 : 1.0 / clipstretch::speedOf (c))
        {
            const auto position = clip.getPosition();
            const auto& tempo = clip.edit.tempoSequence;
            length = beats ? (tempo.toBeats (position.getEnd()) - tempo.toBeats (position.getStart())).inBeats() : position.getLength().inSeconds();

            if (const auto loop = cliploop::loopOf (clip))
            {
                start = loop->start;
                pass = loop->length;
                phase = loop->phase;
            }
            else
            {
                start = position.getOffset().inSeconds() * (beats ? tempo.getBeatsPerSecondAt (position.getStart()) : 1.0);
                pass = length;
            }
        }

        double of (double fileSeconds) const            { return (beats ? warp::atOf (clip, fileSeconds) : fileSeconds) * perSecond; }

        /** The other way: of() only ever rises, so halving the range finds it. */
        double fileSecondsAt (double at, double fileLength) const
        {
            double low = 0, high = fileLength;
            for (int i = 0; i < 60; ++i)
            {
                const auto middle = 0.5 * (low + high);
                (of (middle) < at ? low : high) = middle;
            }
            return 0.5 * (low + high);
        }

        /** The time in the song this far into the clip. */
        tracktion::TimePosition songTime (double intoClip) const
        {
            const auto from = clip.getPosition().getStart();
            if (! beats)
                return from + tracktion::TimeDuration::fromSeconds (intoClip);
            const auto& tempo = clip.edit.tempoSequence;
            return tempo.toTime (tempo.toBeats (from) + tracktion::BeatDuration::fromBeats (intoClip));
        }

        const te::WaveAudioClip& clip;
        const bool beats;
        const double perSecond;
        double start = 0, length = 0, pass = 0, phase = 0;
    };
}

juce::String problemWith (const te::WaveAudioClip& clip)
{
    if (takes::folderIdOf (clip).isNotEmpty())
        return "Take folders can't be sliced. Flatten them first (in the Takes editor).";
    if (clip.getIsReversed())
        return "A reversed clip can't be sliced. Turn Reverse off first.";
    if (! te::AudioFile (clip.edit.engine, fileOf (clip)).isValid())
        return clip.getName() + " can't be sliced: its file is missing or can't be read.";
    return {};
}

juce::File fileOf (const te::WaveAudioClip& clip)
{
    // Tracktion offers its source reference only on a clip it may change.
    return const_cast<te::WaveAudioClip&> (clip).getSourceFileReference().getFile();
}

juce::Range<double> playedPart (const te::WaveAudioClip& clip)
{
    const Content content (clip);
    const auto length = te::AudioFile (clip.edit.engine, fileOf (clip)).getLength();
    return { content.fileSecondsAt (content.start, length), content.fileSecondsAt (content.start + content.pass, length) };
}

std::vector<Slice> cut (juce::Range<double> part, const std::vector<double>& hits, const std::function<float (juce::Range<double>)>& peakOf, int most)
{
    std::vector<double> starts;
    for (const auto hit : hits)
    {
        if (hit < part.getStart() - lead || hit > part.getEnd() - shortest)
            continue;
        const auto start = hit - part.getStart() < shortest ? part.getStart() : hit - lead;
        if (starts.empty() || start - starts.back() >= shortest)
            starts.push_back (start);
    }

    if (starts.empty())
        return {};

    if (starts.front() > part.getStart() && peakOf ({ part.getStart(), starts.front() }) > silent)
        starts.insert (starts.begin(), part.getStart());

    if ((int) starts.size() > most)
    {
        // The first stays whatever it is: without it the start of the loop would be lost.
        std::vector<std::pair<float, double>> byLoudness;
        for (size_t i = 1; i < starts.size(); ++i)
            byLoudness.push_back ({ peakOf ({ starts[i], juce::jmin (part.getEnd(), starts[i] + 0.05) }), starts[i] });
        std::stable_sort (byLoudness.begin(), byLoudness.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });

        starts.resize (1);
        for (size_t i = 0; i < (size_t) most - 1; ++i)
            starts.push_back (byLoudness[i].second);
        std::sort (starts.begin(), starts.end());
    }

    std::vector<Slice> slices;
    for (size_t i = 0; i < starts.size(); ++i)
        slices.push_back ({ starts[i], i + 1 < starts.size() ? starts[i + 1] : part.getEnd() });
    return slices;
}

std::optional<std::vector<Slice>> cutFile (const juce::File& file, juce::AudioFormatManager& formats, juce::Range<double> part, const std::vector<double>& hits)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || ! (reader->sampleRate > 0))
        return {};

    juce::AudioBuffer<float> buffer (2, 8192);
    return cut (part, hits, [&] (juce::Range<double> range)
    {
        const auto at = [&] (double seconds) { return juce::jlimit ((juce::int64) 0, reader->lengthInSamples, (juce::int64) (seconds * reader->sampleRate)); };
        float loudest = 0;
        for (auto pos = at (range.getStart()), end = at (range.getEnd()); pos < end;)
        {
            const auto count = (int) juce::jmin ((juce::int64) buffer.getNumSamples(), end - pos);
            reader->read (&buffer, 0, count, pos, true, true);
            loudest = juce::jmax (loudest, buffer.getMagnitude (0, count));
            pos += count;
        }
        return loudest;
    });
}

te::MidiClip* toPads (te::WaveAudioClip& clip, const juce::String& path, const std::vector<Slice>& slices, juce::Colour colour)
{
    auto& edit = clip.edit;
    auto* um = &edit.getUndoManager();
    auto* from = clip.getTrack();
    if (from == nullptr || slices.empty() || slices.size() > (size_t) drums::numPads)
        return nullptr;

    // As a track of its own is added: below the clip's, in its folder.
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint (*from, false), nullptr);
    if (track == nullptr)
        return nullptr;

    track->setColour (colour);
    track->setName (clip.getName());
    instruments::setKind (*track, "instrument");

    auto plugin = instruments::create (edit, "drums");
    auto* sampler = dynamic_cast<DrumSampler*> (plugin.get());
    if (sampler == nullptr)
    {
        edit.deleteTrack (track.get());
        return nullptr;
    }

    // One group for the slices: a loop plays one hit at a time, and at a faster tempo a slice would
    // still be ringing when the next one starts. The pads left over keep the kit's own sounds, out
    // of that group.
    auto pads = sampler->pads();
    for (size_t i = 0; i < slices.size(); ++i)
    {
        auto pad = drums::PadSettings();
        pad.note = drums::firstNote + (int) i;
        pad.name = "Slice " + juce::String ((int) i + 1);
        pad.file = path;
        pad.start = slices[i].start;
        pad.end = slices[i].end;
        pad.gainDb = juce::jlimit (-48.0f, 12.0f, clip.getGainDB());
        pad.tune = juce::jlimit (-24.0f, 24.0f, (float) clipstretch::pitchOf (clip));
        pad.choke = 1;
        pads[i] = pad;
    }
    for (size_t i = slices.size(); i < pads.size(); ++i)
        if (pads[i].choke == 1)
            pads[i].choke = 2;
    sampler->setPads (pads, nullptr); // part of adding the track
    instruments::appendUserPlugin (*track, plugin);

    const auto range = clip.getPosition().time;
    auto midi = track->insertMIDIClip (clip.getName(), range, nullptr);
    if (midi == nullptr)
    {
        edit.deleteTrack (track.get());
        return nullptr;
    }

    const Content content (clip);
    const auto& tempo = edit.tempoSequence;
    const auto clipStart = tempo.toBeats (range.getStart());

    for (double pass = -content.phase; pass < content.length - 1.0e-6; pass += juce::jmax (0.01, content.pass))
        for (size_t i = 0; i < slices.size(); ++i)
        {
            const auto at = pass + content.of (slices[i].start) - content.start;
            const auto end = juce::jmin (content.length, pass + content.of (slices[i].end) - content.start);

            // A slice the clip starts in the middle of has lost its hit, and one that starts just
            // before the clip's end hasn't reached it (a slice starts a little early).
            const auto toHit = content.of (slices[i].start + 2.0 * lead) - content.of (slices[i].start);
            if (at < -1.0e-4 || at >= content.length - toHit)
                continue;

            const auto first = tempo.toBeats (content.songTime (juce::jmax (0.0, at))) - clipStart;
            const auto last = tempo.toBeats (content.songTime (end)) - clipStart;
            midi->getSequence().addNote (drums::firstNote + (int) i, tracktion::BeatPosition() + first,
                                         juce::jmax (tracktion::BeatDuration::fromBeats (0.01), last - first), 127, 0, nullptr);
        }

    clipedits::setMuted (clip, true, um);
    return midi.get();
}

} // namespace label::slices
