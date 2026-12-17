#include "daw/TempoDetection.h"

// Tracktion keeps TempoDetect out of its public header (it compiles SoundTouch's BPMDetect into
// its own namespace, tracktion_engine_timestretch.cpp); this is the same class it uses.
#include <tracktion_engine/timestretch/tracktion_TempoDetect.h>

namespace label::tempodetect
{

double foldIntoRange (double bpm)
{
    if (! (bpm > 0.0) || ! std::isfinite (bpm))
        return bpm;

    while (bpm < lowestBpm)   bpm *= 2.0;
    while (bpm >= highestBpm) bpm /= 2.0;
    return bpm;
}

Result listen (const juce::File& file, juce::AudioFormatManager& formats, const std::function<bool()>& stop)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return {};

    if (reader->sampleRate < lowestSampleRate)
        return { true, std::nullopt };

    // At most two channels (BPMDetect mixes them to one anyway).
    const auto channels = (int) juce::jmin (2u, reader->numChannels);
    te::TempoDetect detector (channels, reader->sampleRate);

    constexpr int blockSize = 65536;
    juce::AudioBuffer<float> buffer (channels, blockSize);
    for (juce::int64 at = 0; at < reader->lengthInSamples; at += blockSize)
    {
        if (stop && stop())
            return {};

        const auto n = (int) juce::jmin ((juce::int64) blockSize, reader->lengthInSamples - at);
        if (! reader->read (&buffer, 0, n, at, true, channels > 1))
            return {};
        detector.processSection (buffer, n);
    }

    const auto raw = (double) detector.finishAndDetect();
    if (! (raw > 1.0) || ! std::isfinite (raw))
        return { true, std::nullopt };

    auto bpm = foldIntoRange (raw);
    if (std::abs (bpm - std::round (bpm)) < 0.1)
        return { true, std::round (bpm) };
    return { true, std::round (bpm * 100.0) / 100.0 };
}

juce::String cacheKey (const juce::File& file)
{
    return file.getFullPathName() + "|" + juce::String (file.getSize()) + "|" + juce::String (file.getLastModificationTime().toMilliseconds());
}

} // namespace label::tempodetect
