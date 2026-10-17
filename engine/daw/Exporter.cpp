#include "daw/Exporter.h"

namespace label
{

Exporter::~Exporter()
{
    *alive = false;
    stopTimer();
    handle.reset(); // deleting the handle cancels and joins the render thread
}

juce::String Exporter::validate (const Settings& s)
{
    if (s.format != "wav" && s.format != "flac")
        return "Choose WAV or FLAC.";

    if (s.bitDepth != 16 && s.bitDepth != 24 && s.bitDepth != 32)
        return "Bit depth must be 16, 24 or 32.";

    if (s.format == "flac" && s.bitDepth == 32)
        return "FLAC supports 16 or 24-bit.";

    if (s.sampleRate < 22050.0 || s.sampleRate > 192000.0)
        return "Sample rate must be between 22.05 and 192 kHz.";

    return {};
}

void Exporter::start (te::Edit& edit, const Settings& s, const juce::File& destination,
                      std::function<void (float)> onProgress,
                      std::function<void (juce::Result, juce::File)> onDone)
{
    jassert (! isBusy());

    auto& formats = edit.engine.getAudioFileFormatManager();

    te::Renderer::Parameters params (edit);
    params.destFile = destination;
    params.audioFormat = s.format == "flac" ? formats.getFlacFormat() : formats.getWavFormat();
    params.bitDepth = s.bitDepth;
    params.sampleRateForAudio = s.sampleRate;
    // The renderer doesn't extend the range itself; add the tail here so reverbs finish.
    const auto tail = tracktion::TimeDuration::fromSeconds (s.endSeconds.has_value() ? 0.0 : s.tailSeconds);
    const auto end = s.endSeconds.has_value() ? tracktion::TimePosition::fromSeconds (*s.endSeconds) : tracktion::toPosition (edit.getLength() + tail);
    params.time = { tracktion::TimePosition(), end };
    params.endAllowance = tail;
    params.tracksToDo = te::toBitSet (te::getAllTracks (edit));
    params.usePlugins = true;
    params.useMasterPlugins = true; // off by default in Tracktion: exports would skip master effects
    params.ditheringEnabled = s.bitDepth < 32; // dither when reducing to integer samples

    // The writer opens files without truncating them: re-exporting over an existing file
    // (already confirmed in the save dialog) would leave the old header and data behind.
    destination.getParentDirectory().createDirectory();
    destination.deleteFile();
    progressCallback = std::move (onProgress);

    handle = te::EditRenderer::render (params, [this, alive = alive, onDone = std::move (onDone)] (tl::expected<juce::File, std::string> result)
    {
        // Called on the render thread when finished: hop to the message thread.
        juce::MessageManager::callAsync ([this, alive, onDone, result]
        {
            if (! *alive)
                return;

            stopTimer();
            handle.reset();

            if (result.has_value())
                onDone (juce::Result::ok(), *result);
            else
                onDone (juce::Result::fail (result.error().empty() ? std::string ("The export was cancelled.") : result.error()), {});
        });
    });

    startTimerHz (10);
}

void Exporter::cancel()
{
    if (handle != nullptr)
        handle->cancel();
}

void Exporter::timerCallback()
{
    if (handle != nullptr && progressCallback)
        progressCallback (handle->getProgress());
}

} // namespace label
