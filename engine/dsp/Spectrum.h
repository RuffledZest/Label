#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include <array>
#include <atomic>
#include <optional>
#include <vector>

namespace label
{

namespace te = tracktion::engine;

/** What frequencies a sound is made of now, for the drawing behind an effect's curve.

    The audio thread only keeps the latest samples, and only while someone looks; the message thread
    works the spectrum out when it is asked. No locks: a block written while the samples are being
    read can mix old and new ones, which a picture redrawn many times a second doesn't show. */
class SpectrumTap
{
public:
    static constexpr int numBands = 96;     // evenly spread by octaves, 20 Hz to 20 kHz
    static constexpr float floorDb = -120.0f;

    /** Audio thread. Mixes the first two channels to one. */
    void note (const juce::AudioBuffer<float>&, int startSample, int numSamples) noexcept;

    /** Message thread. The level of each band in dB (a full-scale sine reads 0). Nothing until sound
        came since the last call; the first call starts the listening, which ends by itself soon
        after the last one. */
    std::optional<std::vector<float>> take (double sampleRate);

    /** The middle of a band, in Hz. */
    static double bandHz (int band) noexcept;

private:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;

    std::array<std::atomic<float>, (size_t) fftSize> samples {};
    std::atomic<juce::uint32> written { 0 };
    std::atomic<int> blocksToListen { 0 };
    juce::uint32 lastTaken = 0;     // message thread
};

/** An effect whose panel draws the spectrum of what leaves it. */
class ShowsSpectrum
{
public:
    virtual ~ShowsSpectrum() = default;
    SpectrumTap spectrum;
};

/** Tracktion's 4-band EQ, saved as it always was, with a spectrum to look at. */
class EqEffect final : public te::EqualiserPlugin,
                       public ShowsSpectrum
{
public:
    using te::EqualiserPlugin::EqualiserPlugin;
    void applyToBuffer (const te::PluginRenderContext&) override;
};

} // namespace label
