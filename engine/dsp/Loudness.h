#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <optional>
#include <vector>

namespace label
{

/** Live loudness of what Label plays (mixing step 5): ITU-R BS.1770-4 / EBU R128.

    Two halves, one on each side of a lock-free queue:
    - the audio thread (process) K-weights the first two channels, sums their power over 100 ms
      blocks and pushes each block's mean power; it also tracks the true peak (4x oversampled);
    - the message thread (update, then the getters) turns the blocks into momentary (400 ms),
      short-term (3 s) and gated integrated loudness. Integrated keeps a histogram of 400 ms
      blocks in 0.1 LU steps, so a long song needs no growing memory.

    Plain terms: LUFS is "how loud it sounds" on the scale streaming services use; momentary
    follows the music, short-term evens out phrases, integrated is the whole song so far (quiet
    gaps don't count). True peak is the highest the waveform reaches between samples too.

    Audio-thread rules: process() never allocates, locks or does I/O (prepare() allocates).
*/
class LoudnessMeter
{
public:
    LoudnessMeter();

    /** Message thread, while no audio runs through process() (or before the first block). */
    void prepare (double sampleRate);

    /** Audio thread. Mono is measured as one channel; more than two channels: the first two. */
    void process (const float* const* channels, int numChannels, int numSamples) noexcept;

    /** Message thread: takes in the blocks measured since the last call. */
    void update();

    /** Message thread: starts integrated loudness and the true peak again. */
    void reset();

    /** LUFS, or nothing when it's silent (below -70 LUFS, the absolute gate). */
    std::optional<double> momentary() const;
    std::optional<double> shortTerm() const;
    std::optional<double> integrated() const;

    /** dBTP since the last reset, or nothing before any sound. */
    std::optional<double> truePeak() const;

    static constexpr double absoluteGate = -70.0;

private:
    // ---- audio thread ----
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;

        double run (double x) noexcept
        {
            const auto y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    static constexpr int taps = 48, phases = 4, tapsPerPhase = taps / phases;
    std::array<float, taps> interpolator {};
    std::array<std::array<Biquad, 2>, 2> kWeighting {}; // [channel][stage]
    std::array<std::array<float, tapsPerPhase>, 2> history {};
    int historyPos = 0;
    double blockPower = 0.0;
    int blockFill = 0, blockLength = 4800;
    std::atomic<float> peakSinceRead { 0.0f };

    juce::AbstractFifo fifo { 4096 };
    std::vector<float> blocks = std::vector<float> (4096); // mean power per 100 ms block

    // ---- message thread ----
    std::array<double, 30> recent {}; // the last 30 blocks' power (3 s), newest at recentPos - 1
    int recentPos = 0, recentCount = 0;
    static constexpr int bins = 800;  // -70 .. +10 LUFS in 0.1 LU steps
    std::vector<double> binPower = std::vector<double> (bins);
    std::vector<int> binCount = std::vector<int> (bins);
    double truePeakGain = 0.0;

    double windowPower (int numBlocks) const;
};

/** What Tracktion runs on everything Label sends to the audio device (its global output
    processor): measures it with a LoudnessMeter and passes the audio through unchanged. */
class LoudnessTap final : public juce::AudioProcessor
{
public:
    LoudnessTap() = default;

    LoudnessMeter meter;

    const juce::String getName() const override                    { return "Label loudness"; }
    void prepareToPlay (double sampleRate, int) override            { meter.prepare (sampleRate); }
    void releaseResources() override                                {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        meter.process (buffer.getArrayOfReadPointers(), buffer.getNumChannels(), buffer.getNumSamples());
    }

    double getTailLengthSeconds() const override                    { return 0; }
    bool acceptsMidi() const override                               { return false; }
    bool producesMidi() const override                              { return false; }
    juce::AudioProcessorEditor* createEditor() override             { return nullptr; }
    bool hasEditor() const override                                 { return false; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}
    void getStateInformation (juce::MemoryBlock&) override          {}
    void setStateInformation (const void*, int) override            {}
};

} // namespace label
