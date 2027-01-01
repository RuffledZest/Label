#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace label
{

/** Plays an audio file from the browser panel before it is in the song, beside whatever the song
    is playing.

    Plain terms: a background thread reads the file into memory at the device's rate; the audio
    thread only copies from that memory, so it never waits for a disk or a lock of ours. Playing
    starts as soon as the first moments are read. Long files stop after `longestSeconds`. */
class FilePreview final : private juce::AudioIODeviceCallback, private juce::Timer
{
public:
    static constexpr double longestSeconds = 60.0;

    /** A file read into memory, and how far the reading has got. */
    struct Sound
    {
        juce::AudioBuffer<float> samples;     // stereo, at `rate`
        double rate = 0;
        double fileSeconds = 0;               // the whole file's length
        std::atomic<int> ready { 0 };         // frames read so far: all the audio thread may touch
        std::atomic<bool> complete { false }; // no more are coming
    };

    /** Sizes `sound` for `reader`'s file at `rate` (nothing read yet). False if it has no audio. */
    static bool prepare (Sound&, juce::AudioFormatReader&, double rate);

    /** Reads the file into a prepared sound; `stop` ends it early, `onProgress` runs after each block. */
    static void read (Sound&, juce::AudioFormatReader&, const std::function<bool()>& stop, const std::function<void()>& onProgress);

    /** Where a sound has got to, and its fades. Audio thread only, once it plays. */
    struct Voice
    {
        std::shared_ptr<Sound> sound;
        int position = 0;
        int fadeOutLeft = -1; // frames left of the fade a stop asks for (-1: none)
        int start = 0;        // where in the sound it began: it fades in from there

        /** Adds the next `numFrames` to the first two outputs (one: both sides on it). False once over. */
        bool render (float* const* outputs, int numOutputs, int numFrames, bool stopping);
    };

    FilePreview (juce::AudioDeviceManager&, juce::AudioFormatManager&);
    ~FilePreview() override;

    /** Plays `file` instead of what was playing. `started` is told how long the file is, or why it
        can't play; not at all if another play or stop comes first. Message thread. */
    void play (const juce::File&, std::function<void (juce::Result, double seconds)> started, double fromSeconds = 0);

    /** How far into its file the sound is, in seconds; nothing when none plays. */
    std::optional<double> position() const;
    void stop();

    /** The sound ended by itself (not by stop or another play). Message thread. */
    std::function<void()> onEnded;

private:
    void begin (std::shared_ptr<Sound>, int fromFrame);
    void halt();
    void timerCallback() override;

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

    juce::AudioDeviceManager& devices;
    juce::AudioFormatManager& formats;

    // Changed only while the callback is taken off the device (halt, begin).
    Voice voice;
    bool attached = false;
    std::atomic<bool> stopping { false }, over { false };
    std::atomic<int> played { 0 }; // the voice's position, for the message thread

    /** Counts plays and stops: a file still being read for an earlier one gives up. */
    std::shared_ptr<std::atomic<int>> generation = std::make_shared<std::atomic<int>> (0);
    juce::ThreadPool reader { juce::ThreadPoolOptions().withThreadName ("Label preview").withNumberOfThreads (1) };
};

} // namespace label
