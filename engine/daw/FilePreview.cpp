#include "daw/FilePreview.h"
#include "daw/Recording.h"

namespace label
{

namespace
{
    /** Fades at a preview's start, at a stop and where a long file is cut, so none clicks. */
    constexpr double fadeSeconds = 0.005;

    /** How much is read before it starts to play. */
    constexpr double leadSeconds = 0.2;

    constexpr int blockFrames = 4096;
}

bool FilePreview::prepare (Sound& sound, juce::AudioFormatReader& reader, double rate)
{
    if (reader.lengthInSamples <= 0 || reader.numChannels == 0 || ! (reader.sampleRate > 0) || ! (rate > 0))
        return false;

    sound.rate = rate;
    sound.fileSeconds = (double) reader.lengthInSamples / reader.sampleRate;
    sound.samples.setSize (2, juce::jmax (1, (int) std::ceil (juce::jmin (sound.fileSeconds, longestSeconds) * rate)));
    sound.samples.clear();
    return true;
}

void FilePreview::read (Sound& sound, juce::AudioFormatReader& reader, const std::function<bool()>& stop, const std::function<void()>& onProgress)
{
    juce::AudioFormatReaderSource file (&reader, false);
    juce::ResamplingAudioSource source (&file, false, 2);
    source.setResamplingRatio (reader.sampleRate / sound.rate);
    source.prepareToPlay (blockFrames, sound.rate);

    const auto total = sound.samples.getNumSamples();
    const bool cut = sound.fileSeconds > longestSeconds;
    const auto fade = juce::jmin (total, (int) (fadeSeconds * sound.rate));

    for (int at = 0; at < total && ! (stop && stop());)
    {
        const auto n = juce::jmin (blockFrames, total - at);
        source.getNextAudioBlock ({ &sound.samples, at, n });

        // A mono file plays on both sides (its reader leaves the second channel as the first, or silent).
        if (reader.numChannels == 1)
            sound.samples.copyFrom (1, at, sound.samples, 0, at, n);

        if (cut)
            for (int i = juce::jmax (at, total - fade); i < at + n; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    sound.samples.setSample (ch, i, sound.samples.getSample (ch, i) * (float) (total - i) / (float) fade);

        at += n;
        sound.ready.store (at, std::memory_order_release);

        if (onProgress)
            onProgress();
    }

    sound.complete.store (true, std::memory_order_release);
}

bool FilePreview::Voice::render (float* const* outputs, int numOutputs, int numFrames, bool stopping)
{
    if (sound == nullptr)
        return false;

    // Asked before the count: if it is complete, the count is the last one.
    const bool complete = sound->complete.load (std::memory_order_acquire);
    const auto ready = sound->ready.load (std::memory_order_acquire);
    const auto fade = juce::jmax (1, (int) (fadeSeconds * sound->rate));

    if (stopping && fadeOutLeft < 0)
        fadeOutLeft = fade;

    const auto n = juce::jmin (numFrames, ready - position); // fewer: the disk is behind, a gap
    const auto* left = sound->samples.getReadPointer (0);
    const auto* right = sound->samples.getReadPointer (1);

    for (int i = 0; i < n; ++i, ++position)
    {
        if (fadeOutLeft == 0)
            return false;

        auto gain = juce::jmin (1.0f, (float) (position - start + 1) / (float) fade);

        if (fadeOutLeft > 0)
            gain *= (float) fadeOutLeft-- / (float) fade;

        if (numOutputs == 1)
        {
            outputs[0][i] += gain * 0.5f * (left[position] + right[position]);
        }
        else if (numOutputs > 1)
        {
            outputs[0][i] += gain * left[position];
            outputs[1][i] += gain * right[position];
        }
    }

    // Stopped while waiting for the disk: nothing sounds, so there is nothing to fade.
    return fadeOutLeft != 0 && ! (complete && position >= ready) && ! (stopping && n <= 0);
}

//==============================================================================
FilePreview::FilePreview (juce::AudioDeviceManager& d, juce::AudioFormatManager& f) : devices (d), formats (f) {}

FilePreview::~FilePreview()
{
    ++*generation;
    halt();
    reader.removeAllJobs (true, -1); // a read stops at its next block; never killed part-way
}

void FilePreview::play (const juce::File& file, std::function<void (juce::Result, double)> started, double fromSeconds)
{
    stop();

    auto* device = devices.getCurrentAudioDevice();

    if (device == nullptr)
        return started (juce::Result::fail ("There's no audio output to play it through."), 0);

    // The thread's own copy of the path (CLAUDE.md, "Threads and JUCE").
    const auto path = juce::String::fromUTF8 (file.getFullPathName().toRawUTF8());
    const auto rate = device->getCurrentSampleRate();
    const auto mine = generation->load();

    reader.addJob ([this, path, rate, mine, generation = generation, started, fromSeconds]
    {
        const auto stale = [generation, mine] { return generation->load() != mine; };

        if (stale())
            return;

        // Everything handed to the message thread checks `stale` there: a FilePreview that is
        // gone, or was asked for something else since, isn't touched.
        const auto tell = [stale, started] (juce::Result result, double seconds)
        {
            juce::MessageManager::callAsync ([stale, started, result, seconds] { if (! stale()) started (result, seconds); });
        };

        const juce::File f (path);

        if (! f.existsAsFile())
            return tell (juce::Result::fail ("That file isn't there any more."), 0);

        if (recording::isCutOff (f)) // JUCE's reader can crash on one
            return tell (juce::Result::fail (f.getFileName() + " was cut off while it was being recorded, so it can't be played here."), 0);

        std::unique_ptr<juce::AudioFormatReader> source (formats.createReaderFor (f));
        auto sound = std::make_shared<Sound>();

        if (source == nullptr || ! prepare (*sound, *source, rate))
            return tell (juce::Result::fail ("Couldn't play " + f.getFileName() + "."), 0);

        const auto from = juce::jlimit (0, sound->samples.getNumSamples() - 1, (int) (fromSeconds * rate));
        bool begun = false;
        const auto beginOnce = [&]
        {
            if (std::exchange (begun, true))
                return;

            juce::MessageManager::callAsync ([this, stale, sound, started, from]
            {
                if (stale())
                    return;
                begin (sound, from);
                started (juce::Result::ok(), sound->fileSeconds);
            });
        };

        read (*sound, *source, stale, [&] { if (sound->ready.load() >= from + leadSeconds * rate) beginOnce(); });
        beginOnce(); // shorter than the lead
    });
}

void FilePreview::begin (std::shared_ptr<Sound> sound, int fromFrame)
{
    halt(); // what a stop was still fading out (5 ms, long over by now)
    voice = { std::move (sound), fromFrame, -1, fromFrame };
    played = fromFrame;
    stopping = false;
    over = false;
    attached = true;
    devices.addAudioCallback (this);
    startTimer (30);
}

std::optional<double> FilePreview::position() const
{
    if (! attached || stopping.load() || voice.sound == nullptr)
        return {};
    return played.load (std::memory_order_relaxed) / voice.sound->rate;
}

void FilePreview::stop()
{
    ++*generation;
    stopping = true; // the audio thread fades it out; the timer then takes it off
}

void FilePreview::halt()
{
    stopTimer();

    if (std::exchange (attached, false))
        devices.removeAudioCallback (this); // returns once the audio thread is out of it

    voice = {};
}

void FilePreview::timerCallback()
{
    // With no device (unplugged) nothing calls back: it is over then too.
    if (! over.load() && devices.getCurrentAudioDevice() != nullptr)
        return;

    const bool byItself = ! stopping.load();
    halt();

    if (byItself && onEnded)
        onEnded();
}

void FilePreview::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    // The device changed to another rate: this sound was read for the old one.
    if (voice.sound != nullptr && ! juce::approximatelyEqual (device->getCurrentSampleRate(), voice.sound->rate))
        over = true;
}

void FilePreview::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int numSamples,
                                                    const juce::AudioIODeviceCallbackContext&)
{
    for (int i = 0; i < numOutputs; ++i)
        if (outputs[i] != nullptr)
            juce::FloatVectorOperations::clear (outputs[i], numSamples);

    if (! over.load (std::memory_order_relaxed) && ! voice.render (outputs, numOutputs, numSamples, stopping.load (std::memory_order_relaxed)))
        over = true;
    played.store (voice.position, std::memory_order_relaxed);
}

} // namespace label
