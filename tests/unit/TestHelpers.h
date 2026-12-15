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

/** The test engine's "Run inside Label" switch (isolation::install): while one is set, the
    plugins it says yes to load into the tests themselves instead of a helper. Asked when a plugin
    is made, so keep it set while the plugin is used. Null (the default): every plugin in a
    helper, as the app. */
void setRunsInside (std::function<bool (const juce::PluginDescription&)>);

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
    goes away), so a render job started meanwhile waits in the pool's queue. Construct it, then
    REQUIRE (allBusy()). The destructor waits for every job it queued to end, run or not. */
struct BusyBackgroundThreads
{
    BusyBackgroundThreads();
    ~BusyBackgroundThreads();

    /** Pumps the message loop until every pool thread is held (false after timeoutMs). */
    bool allBusy (int timeoutMs = 10000);
    void release();

    juce::WaitableEvent released { true };
    std::atomic<int> started { 0 }, ended { 0 };
    int queued = 0;
};

} // namespace label::test
