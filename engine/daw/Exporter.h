#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>

namespace label
{

namespace te = tracktion::engine;

/** Renders the song to an audio file on a background thread (the UI keeps working),
    reporting progress, and can be cancelled. One export at a time. */
class Exporter final : private juce::Timer
{
public:
    struct Settings
    {
        juce::String format = "wav";    // "wav" or "flac"
        int bitDepth = 24;              // 16, 24, or 32 (WAV only: 32-bit float)
        double sampleRate = 48000.0;
        double tailSeconds = 3.0;       // let reverbs and releases ring out past the last clip
        /** The end marker, when the user placed one: the export stops exactly there (no tail).
            Otherwise it runs to the last clip's end plus the tail. */
        std::optional<double> endSeconds;
    };

    ~Exporter() override;

    /** Checks the settings; empty string if fine, otherwise why not. */
    static juce::String validate (const Settings&);

    /** Starts rendering. onDone gets the written file, or an error message. */
    void start (te::Edit&, const Settings&, const juce::File& destination,
                std::function<void (float progress)> onProgress,
                std::function<void (juce::Result, juce::File)> onDone);

    void cancel();
    bool isBusy() const noexcept    { return handle != nullptr; }

private:
    void timerCallback() override;

    std::shared_ptr<te::EditRenderer::Handle> handle;
    std::function<void (float)> progressCallback;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace label
