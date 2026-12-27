#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <map>
#include <set>

namespace label
{

/** Waveform overviews for the timeline, computed off the message thread.

    For each audio file, a background job writes cache/peaks/<key>.bin: a flat
    float32 array the UI reads directly (new Float32Array(buffer)):

        [0] format version (1)
        [1] source sample rate
        [2] samples per bin
        [3] number of bins
        [4...] min, max, min, max, ...  (per bin, across all channels, -1..1)

    The key changes when the file changes (path + size + modification time).
*/
class PeakCache final
{
public:
    static constexpr int samplesPerBin = 256;

    explicit PeakCache (juce::AudioFormatManager&);
    ~PeakCache();

    /** Returns the key for this file and starts computing its peaks if needed.
        Sets ready to whether the data can be fetched now. */
    juce::String request (const juce::File& audioFile, const juce::File& cacheFolder, bool& ready);

    /** The cached peak file for a key, if it exists. */
    juce::File fileFor (const juce::String& key, const juce::File& cacheFolder) const;

    /** Called on the message thread when a key's peaks finish computing. */
    std::function<void (const juce::String& key)> onReady;

    /** How long a file whose peaks couldn't be made or written (a full disk) waits before another try. */
    juce::uint32 retryAfterMs = 30000;

private:
    static juce::String keyFor (const juce::File&);
    /** Whether the file holds as many bins as it says (not one cut short: a full disk, an older version). */
    bool isWhole (const juce::String& key, const juce::File&);
    void compute (juce::File audioFile, juce::File target, juce::String key);

    juce::AudioFormatManager& formats;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Peaks").withNumberOfThreads (2) };
    juce::StringArray inFlight;
    std::set<juce::String> whole; // looked at already
    std::map<juce::String, juce::uint32> failedAt; // when, for the keys that couldn't be made
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PeakCache)
};

} // namespace label
