#pragma once

#include "vocal/core/VocalRenderer.h"
#include "vocal/core/VocalScore.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace label::plugin
{

/**
    "Label Vocal": Label's vocal engine as an instrument plugin for other DAWs (M7, docs/plan-m7.md).
    The notes, lyrics, curves and voice live inside the plugin (its own Vocal Editor) and are saved
    with the host's project; the plugin plays its rendered phrases in time with the host's playhead.

    It sings through the same render cache as a vocal track in Label (vocal::TrackRenderer): worker
    threads render phrases ahead of time, the audio thread only copies finished audio.

    Where the song is: the host's beat position (ppq) at its tempo, which every host gives (Label's
    plugin helper gives no time in seconds). The score is in beats; it is placed in seconds at the
    tempo the host last reported, and placed again when that changes.

    Bouncing offline (the host says so with setNonRealtime), a block waits for its phrases to be
    rendered rather than leave silence in the file (up to a minute, once per score); playing live
    it never waits.

    Threads: the score, voice and language change on the message thread. Hosts may save the state
    from another thread, so those changes and getStateInformation hold stateLock (never the audio
    thread, which only reads the render cache and atomics).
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

    /** The plugin's state as saved in the host's project, versioned like project.json (every
        format change ships a migration; see docs/plugin-state.md):

        Version 2 (UTF-8 JSON):
            { "format": "Label Vocal", "version": 2, "voice": folder, "language": "ja" | "en",
              "notes": [...], "curves": {...}, "expression": n }
        with notes, curves and expression as a vocal clip in project.json (vocal::writeJson).
        Properties it doesn't know (from a newer Label Vocal) are kept and written back.

        Version 1 (step 1, a juce::ValueTree "LabelVocal" with "voice" and "language") sang a fixed
        test phrase; it opens as version 2 with that phrase as its notes. */
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr int stateVersion = 2;

    //==============================================================================
    // Message thread.

    /** The voice it sings with: a UTAU voicebank or DiffSinger voice folder. */
    juce::File getVoiceFolder() const;
    void setVoiceFolder (const juce::File&);

    /** The lyrics' language: "ja" (Japanese, the default) or "en" (English: a DiffSinger voice
        sings it with its English dictionary, a UTAU voicebank with its Japanese sounds). */
    juce::String getLanguage() const;
    void setLanguage (const juce::String&);

    /** The notes and curves, in beats from the song's start. */
    vocal::Score getScore() const;
    void setScore (vocal::Score);

    /** Replaces the notes with a MIDI file's (vocal::readMidiFile). Returns why not, if it can't. */
    juce::String importMidiFile (const juce::File&);

    /** Gives the notes, in order, the syllables of a typed lyric line (vocal::applyLyrics). */
    void setLyrics (const juce::String& text);

    /** Why the chosen voice can't sing (empty when it can, or none is chosen). */
    juce::String getVoiceProblem() const                { return voiceProblem; }

    /** The version of the last state the host gave it, if newer than this plugin's. */
    int getNewerStateVersion() const                    { return newerVersion; }

    /** Any thread. How far rendering has got. */
    vocal::TrackRenderer::Status getRenderStatus() const { return renderer.getStatus(); }

    /** Called on the message thread when the score, voice or language change (the editor). */
    std::function<void()> onChange;

    /** The phrase step 1 sang (and a version 1 state opens with): さ く ら, A4 B4 C5, a beat each
        from the song's start. */
    static vocal::Score testPhrase();

private:
    struct State
    {
        juce::File voice;
        juce::String language { "ja" };
        vocal::Score score;
        juce::var kept;     // the object read, with properties a newer version wrote
        int version = stateVersion;
    };

    static std::optional<State> parseState (const void* data, int sizeInBytes);
    void applyState (State);
    void changed();

    void handleAsyncUpdate() override;
    void updateScore();
    void waitForPhrases (double bpm) noexcept;

    vocal::TrackRenderer renderer;
    juce::SharedResourcePointer<vocal::VocalEngine> engine;

    mutable juce::CriticalSection stateLock;
    State state;                        // stateLock; changed on the message thread
    juce::String voiceProblem;          // message thread
    int newerVersion = 0;               // message thread

    std::atomic<double> hostBpm { 120.0 };      // the tempo at the last block
    std::atomic<double> scoredBpm { 0.0 };      // the tempo the notes were last placed at
    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<bool> gaveUp { false };         // a bounce waited the longest for this score already

    JUCE_DECLARE_WEAK_REFERENCEABLE (LabelVocalProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabelVocalProcessor)
};

} // namespace label::plugin
