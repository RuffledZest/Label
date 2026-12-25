#include "daw/DrumHits.h"
#include "daw/ClipContent.h"
#include "daw/ClipEdits.h"
#include "daw/Transients.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace label::drumhits
{

namespace
{
    /** How much of a hit is listened to: long enough for two waves of the lowest kick. */
    constexpr double listenSeconds = 0.09;

    /** Quieter than the loudest hit by this much isn't one. */
    constexpr float faintest = 0.01f; // -40 dB
}

Sound soundOf (const float* samples, int numBefore, int numHit, double sampleRate)
{
    // Filters, not a spectrum: the two moments differ in length, and a kick's few low waves would
    // smear differently in each.
    const auto energyAdded = [&] (std::vector<juce::IIRCoefficients> stages)
    {
        std::vector<float> band (samples, samples + numBefore + numHit);
        for (const auto& c : stages)
        {
            juce::IIRFilter filter;
            filter.setCoefficients (c);
            filter.processSamples (band.data(), (int) band.size());
        }

        double before = 0, hit = 0;
        for (int i = 0; i < numBefore; ++i)
            before += (double) band[(size_t) i] * band[(size_t) i];
        for (int i = numBefore; i < numBefore + numHit; ++i)
            hit += (double) band[(size_t) i] * band[(size_t) i];
        return juce::jmax (0.0, hit - (numBefore > 0 ? before * numHit / numBefore : 0.0)); // as loud, over as long
    };

    // Two of each make a slope of 24 dB per octave that is 6 dB down at the crossover.
    const auto q = 0.7071;
    const auto below = [&] (double hz) { return juce::IIRCoefficients::makeLowPass (sampleRate, hz, q); };
    const auto above = [&] (double hz) { return juce::IIRCoefficients::makeHighPass (sampleRate, hz, q); };
    const auto low = energyAdded ({ below (150.0), below (150.0) });
    const auto middle = energyAdded ({ above (150.0), above (150.0), below (3000.0), below (3000.0) });
    const auto high = energyAdded ({ above (3000.0), above (3000.0) });
    const auto all = low + middle + high;

    return all > 0 ? Sound { (float) std::sqrt (all), (float) (low / all), (float) (high / all) } : Sound {};
}

int drumOf (Sound s)
{
    // Halfway between them, measured on Label's own kits: kicks have 0.66 or more of their sound
    // down low and snares under 0.05; hi-hats 0.79 or more up high and snares under 0.46.
    return s.low > 0.35f ? kick : s.high > 0.62f ? hat : snare;
}

std::vector<double> timesIn (const std::vector<float>& mono, double sampleRate)
{
    auto times = transients::detect (mono.data(), (juce::int64) mono.size(), sampleRate);

    auto treble = mono;
    for (int stage = 0; stage < 2; ++stage)
    {
        juce::IIRFilter filter;
        filter.setCoefficients (juce::IIRCoefficients::makeHighPass (sampleRate, juce::jmin (5000.0, 0.4 * sampleRate), 0.7071));
        filter.processSamples (treble.data(), (int) treble.size());
    }

    // Its loudness every 2.5 ms: a hit at least doubles the loudest of the 20 ms before it. Ringing
    // noise wobbles by a tenth, and a voice's "s" swells more slowly.
    const auto step = juce::jmax (1, (int) (sampleRate * 0.0025));
    std::vector<float> levels;
    for (int at = 0; at + step <= (int) treble.size(); at += step)
    {
        double sum = 0;
        for (int i = at; i < at + step; ++i)
            sum += (double) treble[(size_t) i] * treble[(size_t) i];
        levels.push_back ((float) std::sqrt (sum / step));
    }

    // Only a treble that counts for something: a lone kick's is the last trace of its click.
    const auto loudest = juce::FloatVectorOperations::findMinAndMax (mono.data(), (int) mono.size());
    const auto least = 0.5f * faintest * juce::jmax (loudest.getEnd(), -loudest.getStart());
    const auto whole = times;

    for (size_t k = 1; k < levels.size(); ++k)
    {
        const auto before = *std::max_element (levels.begin() + (std::ptrdiff_t) (k > 8 ? k - 8 : 0), levels.begin() + (std::ptrdiff_t) k);
        if (levels[k] < least || levels[k] < 2.0f * before)
            continue;

        const auto t = (double) k * step / sampleRate;
        if (std::none_of (whole.begin(), whole.end(), [t] (double w) { return std::abs (w - t) < transients::minGapSeconds; }))
            times.push_back (t);
        k += (size_t) (transients::minGapSeconds / 0.0025); // the same hit's next moments
    }

    std::sort (times.begin(), times.end());
    return times;
}

std::vector<Hit> hear (const std::vector<float>& mono, double sampleRate, const std::vector<double>& times)
{
    struct Heard { double time; int note; float level, peak; };
    std::vector<Heard> heard;
    float loudest = 0;

    for (size_t i = 0; i < times.size(); ++i)
    {
        // Up to the next hit, and before it from the last one: their sounds are their own.
        const auto next = i + 1 < times.size() ? times[i + 1] : times[i] + listenSeconds;
        const auto last = i > 0 ? 0.5 * (times[i - 1] + times[i]) : 0.0;
        const auto at = [&] (double seconds) { return juce::jlimit (0, (int) mono.size(), (int) (seconds * sampleRate)); };
        const auto from = at (juce::jmax (times[i] - 0.5 * listenSeconds, last)), hit = at (times[i]), end = at (juce::jmin (times[i] + listenSeconds, next));
        if (end - hit < 16)
            continue;

        const auto range = juce::FloatVectorOperations::findMinAndMax (mono.data() + hit, end - hit);
        const auto peak = juce::jmax (range.getEnd(), -range.getStart());
        const auto sound = soundOf (mono.data() + from, hit - from, end - hit, sampleRate);
        heard.push_back ({ times[i], drumOf (sound), sound.level, peak });
        loudest = juce::jmax (loudest, peak);
    }

    std::map<int, float> loudestOf;
    for (const auto& h : heard)
        loudestOf[h.note] = juce::jmax (loudestOf[h.note], h.level);

    std::vector<Hit> hits;
    for (const auto& h : heard)
        if (h.peak > faintest * loudest && h.level > 0)
            // The kits play a note's velocity squared (dsp/DrumPlayer).
            hits.push_back ({ h.time, h.note, juce::jlimit (1, 127, juce::roundToInt (127.0f * std::sqrt (h.level / loudestOf[h.note]))) });
    return hits;
}

std::optional<std::vector<Hit>> hearFile (const juce::File& file, juce::AudioFormatManager& formats, juce::Range<double> part)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || ! (reader->sampleRate > 0))
        return {};

    // From a little before: a hit right at the start is found by the rise into it.
    const auto from = juce::jmax ((juce::int64) 0, (juce::int64) ((part.getStart() - 0.1) * reader->sampleRate));
    const auto to = juce::jmin (reader->lengthInSamples, (juce::int64) (part.getEnd() * reader->sampleRate), from + (juce::int64) std::numeric_limits<int>::max() / 4);
    std::vector<float> mono ((size_t) juce::jmax ((juce::int64) 0, to - from));

    juce::AudioBuffer<float> block (2, 65536);
    for (size_t at = 0; at < mono.size(); at += (size_t) block.getNumSamples())
    {
        const auto count = (int) juce::jmin (mono.size() - at, (size_t) block.getNumSamples());
        reader->read (&block, 0, count, from + (juce::int64) at, true, true);
        juce::FloatVectorOperations::copyWithMultiply (mono.data() + at, block.getReadPointer (0), 0.5f, count);
        juce::FloatVectorOperations::addWithMultiply (mono.data() + at, block.getReadPointer (1), 0.5f, count);
    }

    const auto start = from / reader->sampleRate;
    auto times = timesIn (mono, reader->sampleRate);
    std::erase_if (times, [&] (double t) { return t + start < part.getStart() - 0.003; });
    auto hits = hear (mono, reader->sampleRate, times);
    for (auto& h : hits)
        h.time += start;
    return hits;
}

te::MidiClip* write (te::WaveAudioClip& clip, const std::vector<Hit>& hits, te::AudioTrack& track)
{
    if (hits.empty())
        return nullptr;

    auto midi = track.insertMIDIClip (clip.getName(), clip.getPosition().time, nullptr);
    if (midi == nullptr)
        return nullptr;

    const ClipContent content (clip);
    const auto& tempo = clip.edit.tempoSequence;
    const auto clipStart = tempo.toBeats (clip.getPosition().getStart());

    for (double pass = -content.phase; pass < content.length - 1.0e-6; pass += juce::jmax (0.01, content.pass))
        for (const auto& hit : hits)
        {
            // A hit found a hair before the part it's in is on its edge.
            auto at = pass + content.of (hit.time) - content.start;
            if (at < 0.0 && at > -0.005)
                at = 0.0;
            if (at < 0.0 || at >= content.length - 1.0e-6)
                continue;

            const auto start = tempo.toBeats (content.songTime (at)) - clipStart;
            const auto left = tempo.toBeats (clip.getPosition().getEnd()) - clipStart - start;
            midi->getSequence().addNote (hit.note, tracktion::BeatPosition() + start,
                                         juce::jlimit (tracktion::BeatDuration::fromBeats (0.01), tracktion::BeatDuration::fromBeats (0.25), left),
                                         hit.velocity, 0, nullptr);
        }

    clipedits::setMuted (clip, true, &clip.edit.getUndoManager());
    return midi.get();
}

} // namespace label::drumhits
