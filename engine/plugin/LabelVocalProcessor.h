#pragma once

#include "vocal/core/VocalRenderer.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace label::plugin
{

/**
    "Label Vocal": Label's vocal engine as an instrument plugin for other DAWs (M7, docs/plan-m7.md).
    The notes, lyrics and voice live inside the plugin (its own Vocal Editor) and are saved with the
    host's project; the plugin plays its rendered phrases in time with the host's playhead.

    Step 1: it loads a voice (UTAU voicebank or DiffSinger voice) and sings a fixed test phrase,
    さ く ら on the first three beats, through the same render cache as a vocal track in Label
    (vocal::TrackRenderer): worker threads render phrases ahead of time, the audio thread only copies
    finished audio. Its notes and the Vocal Editor come in steps 2 and 4.

    Where the song is: the host's beat position (ppq) at its tempo, which every host gives (Label's
    plugin helper gives no time in seconds). Notes are placed in seconds at the tempo the host last
    reported; a tempo change re-places them (only the cache's timing, nothing is re-rendered).

    Bouncing offline (the host says so with setNonRealtime), a block waits for its phrases to be
    rendered rather than leave silence in the file; playing live it never waits.
*/
class LabelVocalProcessor final : public juce::AudioProcessor,
                                  private juce::AsyncUpdater
{
public:
    LabelVocalProcessor();
    ~LabelVocalProcessor() override;

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }

    const juce::String getName() const override         { return JucePlugin_Name; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return false; }
    bool isMidiEffect() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 0.0; }

    int getNumPrograms() override                       { return 1; }
    int getCurrentProgram() override                    { return 0; }
    void setCurrentProgram (int) override               {}
    const juce::String getProgramName (int) override    { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    /** The plugin's state as saved in the host's project: a juce::ValueTree "LabelVocal" with a
        "version" (stateVersion), versioned like project.json: every format change ships a
        migration. Version 1: "voice" (the voice's folder) and "language" ("ja" or "en"). */
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr int stateVersion = 1;

    /** Message thread. The voice it sings with: a UTAU voicebank or DiffSinger voice folder. */
    juce::File getVoiceFolder() const                   { return voiceFolder; }
    void setVoiceFolder (const juce::File&);

    /** Message thread. Why the chosen voice can't sing (empty when it can, or none is chosen). */
    juce::String getVoiceProblem() const                { return voiceProblem; }

    /** Any thread. How far rendering has got. */
    vocal::TrackRenderer::Status getRenderStatus() const { return renderer.getStatus(); }

    /** The test phrase step 1 sings: さ く ら, A4 B4 C5, a beat each from the song's start. */
    static std::vector<vocal::VocalNote> testPhrase (double bpm);

private:
    void handleAsyncUpdate() override;
    void updateScore();
    void waitForPhrases (double bpm) noexcept;

    vocal::TrackRenderer renderer;
    juce::SharedResourcePointer<vocal::VocalEngine> engine;

    juce::File voiceFolder;             // message thread
    juce::String language { "ja" };     // message thread
    juce::String voiceProblem;          // message thread

    std::atomic<double> hostBpm { 120.0 };      // the tempo at the last block
    std::atomic<double> scoredBpm { 0.0 };      // the tempo the notes were last placed at
    std::atomic<double> sampleRate { 48000.0 };

    JUCE_DECLARE_WEAK_REFERENCEABLE (LabelVocalProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabelVocalProcessor)
};

} // namespace label::plugin
