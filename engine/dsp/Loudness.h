#pragma once

#include <tracktion_engine/tracktion_engine.h>

#include "dsp/OutputGuard.h"

#include <atomic>
#include <optional>

namespace label
{

namespace te = tracktion::engine;

/** Live loudness of what Label plays (mixing step 5): ITU-R BS.1770-4 / EBU R128.

    A thin layer over Tracktion's te::LoudnessMeter, the meter the export report's file analyser
    uses, so the live readout and the report measure the same way: momentary (400 ms),
    short-term (3 s), gated integrated loudness and the 4x-oversampled true peak.

    Plain terms: LUFS is "how loud it sounds" on the scale streaming services use; momentary
    follows the music, short-term evens out phrases, integrated is the whole song so far (quiet
    gaps don't count). True peak is the highest the waveform reaches between samples too.

    Threads: process() is the audio thread's (no allocation, locks or I/O); prepare() allocates
    and runs while no audio goes through process(); the rest is the message thread's. Tracktion
    publishes its readings as one snapshot that any thread can read without a lock.
*/
class LoudnessMeter
{
public:
    /** While no audio runs through process() (or before the first block). Blocks longer than
        maxBlockSize are measured in pieces. */
    void prepare (double sampleRate, int maxBlockSize = 4096);

    /** Audio thread. Mono is measured as one channel; more than two channels: the first two. */
    void process (const float* const* channels, int numChannels, int numSamples) noexcept;

    /** Starts integrated loudness, the peaks and the held maxima again. The readings are empty
        from now until the audio thread has applied the reset (its next block). */
    void reset();

    /** LUFS, or nothing when it's silent (below -70 LUFS, the absolute gate). */
    std::optional<double> momentary() const;
    std::optional<double> shortTerm() const;
    std::optional<double> integrated() const;

    /** dBTP since the last reset, or nothing before any sound. */
    std::optional<double> truePeak() const;

    static constexpr double absoluteGate = -70.0;

private:
    te::LoudnessMeter meter;
    std::atomic<uint32_t> resetsWanted { 0 };   // counted by reset()
    std::atomic<uint32_t> resetsApplied { 0 };  // the last of them the audio thread has applied

    std::optional<te::LoudnessMeter::Readings> readings() const;
};

/** What Tracktion runs on everything Label sends to the audio device (its global output
    processor): the OutputGuard turns it off if it is dangerously loud, then a LoudnessMeter
    measures what is left. Both belong to DawEngine and outlive the tap; one tap at a time uses
    them. */
class LoudnessTap final : public juce::AudioProcessor
{
public:
    LoudnessTap (LoudnessMeter& m, OutputGuard& g) : meter (m), guard (g) {}

    /** Tracktion wraps the device's output channels in a juce::AudioBuffer for this processor,
        which allocates its channel list on every block from 32 channels up: Label installs the
        tap only below that (DawEngine::updateLoudnessTap). */
    static constexpr int maxOutputChannels = 31;

    LoudnessMeter& meter;
    OutputGuard& guard;

    const juce::String getName() const override                    { return "Label loudness"; }
    void prepareToPlay (double sampleRate, int blockSize) override
    {
        guard.prepare (sampleRate);
        meter.prepare (sampleRate, blockSize);
    }

    void releaseResources() override                                {}
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        guard.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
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
