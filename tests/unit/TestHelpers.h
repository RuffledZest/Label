#pragma once

#include <doctest.h>
#include <tracktion_engine/tracktion_engine.h>

namespace label::test
{

namespace te = tracktion::engine;

/** One headless engine for all tests: no audio device is opened, so tests run
    the same on a laptop and on a CI machine without a sound card. */
te::Engine& engine();
void destroyEngine();

/** A fresh, empty folder that is deleted when this object goes away. */
struct TempFolder
{
    TempFolder();
    ~TempFolder();
    juce::File dir;
};

/** Writes a 48 kHz stereo 24-bit WAV of `seconds` length: a sine at `hz` and `amplitude`. */
juce::File writeSine (const juce::File& file, double seconds, double hz = 220.0, float amplitude = 0.5f);

/** Reads a whole audio file into memory (channels x samples). */
juce::AudioBuffer<float> readAudio (const juce::File& file, double* sampleRate = nullptr);

/** Pumps the message loop until `condition` is true or `timeoutMs` passes. */
bool waitFor (std::function<bool()> condition, int timeoutMs = 5000);

/** Keeps every thread of Tracktion's background job pool busy until release() (or until this
    goes away), so a render job started meanwhile waits in the pool's queue. */
struct BusyBackgroundThreads
{
    BusyBackgroundThreads();
    ~BusyBackgroundThreads();
    void release();

    juce::WaitableEvent released { true };
    std::atomic<int> busy { 0 };
};

} // namespace label::test
