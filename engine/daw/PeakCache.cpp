#include "daw/PeakCache.h"

namespace label
{

PeakCache::PeakCache (juce::AudioFormatManager& f)
    : formats (f)
{
}

PeakCache::~PeakCache()
{
    *alive = false;
    pool.removeAllJobs (true, 10000);
}

juce::String PeakCache::keyFor (const juce::File& file)
{
    const auto identity = file.getFullPathName() + "|" + juce::String (file.getSize())
                        + "|" + juce::String (file.getLastModificationTime().toMilliseconds());
    return juce::String::toHexString (identity.hashCode64());
}

juce::File PeakCache::fileFor (const juce::String& key, const juce::File& cacheFolder) const
{
    // Keys are hex only, so this can't escape the cache folder.
    if (key.isEmpty() || ! key.containsOnly ("0123456789abcdef"))
        return {};

    return cacheFolder.getChildFile ("peaks").getChildFile (key + ".bin");
}

juce::String PeakCache::request (const juce::File& audioFile, const juce::File& cacheFolder, bool& ready)
{
    const auto key = keyFor (audioFile);
    const auto target = fileFor (key, cacheFolder);
    ready = target.existsAsFile();

    if (! ready && ! inFlight.contains (key) && audioFile.existsAsFile())
    {
        inFlight.add (key);
        pool.addJob ([this, audioFile, target, key] { compute (audioFile, target, key); });
    }

    return key;
}

void PeakCache::compute (juce::File audioFile, juce::File target, juce::String key)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (audioFile));
    std::vector<float> data;

    if (reader != nullptr && reader->lengthInSamples > 0)
    {
        const auto numChannels = (int) juce::jlimit (1u, 8u, reader->numChannels);
        const auto numBins = (reader->lengthInSamples + samplesPerBin - 1) / samplesPerBin;

        data.reserve (4 + (size_t) numBins * 2);
        data.insert (data.end(), { 1.0f, (float) reader->sampleRate, (float) samplesPerBin, (float) numBins });

        constexpr int binsPerChunk = 1024;
        juce::AudioBuffer<float> buffer (numChannels, samplesPerBin * binsPerChunk);

        for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += buffer.getNumSamples())
        {
            const auto count = (int) std::min<juce::int64> (buffer.getNumSamples(), reader->lengthInSamples - pos);
            reader->read (&buffer, 0, count, pos, true, numChannels > 1);

            for (int binStart = 0; binStart < count; binStart += samplesPerBin)
            {
                const auto binLength = std::min (samplesPerBin, count - binStart);
                float lo = 0.0f, hi = 0.0f;

                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const auto range = juce::FloatVectorOperations::findMinAndMax (buffer.getReadPointer (ch, binStart), binLength);
                    lo = std::min (lo, range.getStart());
                    hi = std::max (hi, range.getEnd());
                }

                data.push_back (lo);
                data.push_back (hi);
            }
        }

        target.getParentDirectory().createDirectory();
        juce::TemporaryFile temp (target);

        if (temp.getFile().replaceWithData (data.data(), data.size() * sizeof (float)))
            temp.overwriteTargetFileWithTemporary();
    }

    juce::MessageManager::callAsync ([this, key, alive = alive]
    {
        if (! *alive)
            return;

        inFlight.removeString (key);

        if (onReady)
            onReady (key);
    });
}

} // namespace label
