#pragma once

#include "plugin/UndoHistory.h"
#include "vocal/core/TempoMap.h"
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

    Where the song is: the host's beat position (ppq), which every host gives (Label's plugin
    helper gives no time in seconds). Each block plays the rendered audio at the time of its beat,
    so loops, jumps and the host's tempo changes stay on the beat. A block that runs past the end
    of the host's loop plays the rest from the loop's start.

    The tempo: the score is in beats, but phrases are rendered in seconds, and plugin formats give
    only the tempo at each block, never the host's whole tempo map. So the plugin keeps the map it
    has heard (vocal::TempoMap, saved with its state) and places the notes with it; a block that
    hears a tempo the map doesn't have tells the message thread, which learns it and places the
    notes again. A phrase inside one tempo only moves (no new render); one across a new tempo
    change is rendered again. A tempo change the host made between two blocks is put on the
    likeliest beat between them (TempoMap::likelyChangeBeat).

    Bouncing offline (the host says so with setNonRealtime, or CLAP's render extension), a block
    waits for the notes to be placed at the tempo it hears and for its phrases to be rendered,
    rather than leave silence in the file: as long as phrases keep finishing, however slowly; two
    minutes without one is a stuck render, given up on once per score. Live it never waits.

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
              "speaker": the voice's colour (absent: its first), "notes": [...], "curves": {...}, "expression": n }
        with notes, curves and expression as a vocal clip in project.json (vocal::writeJson).
        Properties it doesn't know (from a newer Label Vocal) are kept and written back.

        Version 1 (step 1, a juce::ValueTree "LabelVocal" with "voice" and "language") sang a fixed
        test phrase; it opens as version 2 with that phrase as its notes. */
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr int stateVersion = 2;

    //==============================================================================
    // Message thread.

    /** What the user edits, and what an undo step brings back: the voice and its colour, the
        language and the notes and curves (not the tempo, which is the host's). */
    struct Part
    {
        juce::File voice;
        juce::String language { "ja" };
        vocal::Score score;
        juce::String speaker;   // the colour a DiffSinger voice with several sings in (empty: the first)

        bool operator== (const Part&) const = default;
    };

    Part getPart() const;

    /** A slider drag: "start" makes the undo step, "update" and "end" join it. */
    enum class Gesture { none, start, update, end };

    /** Replaces the part, as one undo step named `name` (the plugin's own undo list: hosts have
        no way to take a plugin's steps into theirs). An edit that changes nothing does nothing. */
    void edit (const juce::String& name, Part, Gesture = Gesture::none);

    bool undo();
    bool redo();
    const UndoHistory<Part>& getHistory() const         { return history; }

    /** Sings one note on its own while the host is stopped (the editor's feedback while placing
        and dragging notes), as a vocal track in Label does. UTAU voices only, as in Label.
        Returns why it can't, if it can't. */
    juce::String audition (int pitch, const juce::String& lyric, double seconds);

    /** Any thread. Where the host's playhead was at the last block, in seconds as the notes are
        placed (vocal::TempoMap), whether it was playing, and the host's time signature. */
    struct HostPosition
    {
        double seconds = 0;
        bool playing = false;
        int numerator = 4, denominator = 4;
    };

    HostPosition getHostPosition() const noexcept;

    /** The tempo the notes are placed with: the rendered view (getRenderer().getView()) is in
        seconds at this tempo. */
    vocal::TempoMap getPlacedTempo() const;

    /** Message thread: the rendered phrases (getView), the sound each note starts (getPhonemes). */
    const vocal::TrackRenderer& getRenderer() const     { return renderer; }
    vocal::VocalEngine& getEngine()                     { return *engine; }

    /** Where DiffSinger voices find their vocoders: the folder chosen in Label Vocal, else the one
        chosen in Label (its Preferences), so a user who set it in Label needn't set it again.
        Setting it applies to every Label Vocal in the host (they share the vocal engine). */
    juce::File getVocodersFolder() const;
    void setVocodersFolder (const juce::File&);

    /** The editor window's size, kept with the host's project ("window"; 0 x 0 until resized). */
    juce::Point<int> getWindowSize() const;
    void setWindowSize (juce::Point<int>);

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

    /** Called on the message thread when the score, voice, language or undo list change (the editor). */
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
        vocal::TempoMap tempo;  // the host's tempo as heard so far
        juce::Point<int> window;    // the editor's size, if the user resized it
        juce::var kept;     // the object read, with properties a newer version wrote
        int version = stateVersion;
        juce::String speaker;       // Part::speaker
    };

    /** The tempo the current notes were placed with, as the audio thread reads it: immutable,
        swapped by the message thread, deleted only when the audio thread isn't reading it (the
        same hand-over as TrackRenderer's playlists). */
    struct Placement
    {
        vocal::TempoMap tempo;
    };

    /** A tempo a block heard that the placed map doesn't have: from `beat` on, `bpm`. */
    struct Heard
    {
        double beat = 0, bpm = 120;
        bool ifOneTempo = false;    // only if the map has one tempo (nothing was placed yet)
    };

    static std::optional<State> parseState (const void* data, int sizeInBytes);
    void applyState (State);
    void changed();

    void handleAsyncUpdate() override;
    void updateScore();
    void waitForPhrases (int heardUpTo) noexcept;

    // Audio thread.
    const Placement* claimPlacement() noexcept;
    void releasePlacement() noexcept                { placementInUse.store (nullptr); }
    void listenToTempo (const juce::AudioPlayHead::PositionInfo&, double bpm, int numSamples) noexcept;
    void play (const juce::AudioPlayHead::PositionInfo&, double bpm, juce::AudioBuffer<float>&) noexcept;
    void publishPosition (const juce::AudioPlayHead::PositionInfo&, bool playing) noexcept;
    void applyPart (Part);

    vocal::TrackRenderer renderer;
    juce::SharedResourcePointer<vocal::VocalEngine> engine;

    mutable juce::CriticalSection stateLock;
    State state;                        // stateLock; changed on the message thread
    juce::String voiceProblem;          // message thread
    UndoHistory<Part> history;          // message thread
    bool inGesture = false;             // message thread
    int newerVersion = 0;               // message thread

    std::atomic<const Placement*> placement { nullptr }, placementInUse { nullptr };
    std::vector<std::unique_ptr<const Placement>> placements;  // current and retired; message thread

    // Tempos heard, audio thread -> message thread (single writer, single reader, no locks).
    static constexpr int heardCapacity = 256;
    juce::AbstractFifo heardFifo { heardCapacity };
    std::array<Heard, heardCapacity> heard;
    std::atomic<int> heardCount { 0 };      // sent by the audio thread
    std::atomic<int> placedCount { 0 };     // of those, learned and placed by the message thread

    // Audio thread only: the block before (to tell a tempo change from a jump).
    double previousBeat = 0, previousEnd = 0, previousBpm = 0;
    bool previousPlayed = false;
    double sentBpm = 0;

    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<double> hostSeconds { 0.0 };
    std::atomic<bool> hostPlaying { false };
    std::atomic<int> hostNumerator { 4 }, hostDenominator { 4 };
    std::atomic<bool> gaveUp { false };         // a bounce waited the longest for this score already

    JUCE_DECLARE_WEAK_REFERENCEABLE (LabelVocalProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabelVocalProcessor)
};

} // namespace label::plugin
