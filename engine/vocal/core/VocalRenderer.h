#pragma once

#include "vocal/utau/Synthesizer.h"
#include <juce_events/juce_events.h>
#include <condition_variable>
#include <set>

namespace label::vocal
{

/** What all vocal tracks share: the render threads, the voice analysis cache and the
    loaded voicebanks. One per app, held through juce::SharedResourcePointer. */
class VocalEngine
{
public:
    VocalEngine();
    ~VocalEngine();

    juce::ThreadPool& getPool()                 { return pool; }
    AnalysisCache& getAnalysis()                { return analysis; }

    /** The voicebank in this folder, loaded once and shared (reloaded if its oto.ini changed).
        nullptr and a reason in `error` if it isn't a voicebank. */
    std::shared_ptr<const Voicebank> getVoicebank (const juce::File& folder, juce::String& error);

private:
    juce::ThreadPool pool;
    AnalysisCache analysis;

    struct Loaded { std::shared_ptr<const Voicebank> bank; juce::Time otoTime; };
    std::mutex banksLock;
    std::map<juce::String, Loaded> banks;
};

/** One vocal track's render cache.

    The message thread says what to sing (setScore). The track's notes are split into
    phrases; each phrase is rendered once on a worker thread and kept, keyed by its
    content, so editing one phrase re-renders only that phrase, and moving a phrase in
    time re-renders nothing. The audio thread only reads finished phrase audio: it never
    waits for, allocates for or locks against a render. A phrase that isn't rendered
    yet is silent until it is.

    How the audio thread reads safely (plain terms): the list of finished phrases is an
    immutable object. To change it, the message thread builds a new list and swaps a
    pointer to it. The audio thread marks the list it is reading ("in use"); old lists
    are deleted only when the audio thread is no longer reading them.
*/
class TrackRenderer final : private juce::AsyncUpdater
{
public:
    TrackRenderer();
    ~TrackRenderer() override;

    /** Message thread. What to sing; starts rendering whatever isn't cached. */
    void setScore (std::shared_ptr<const Voicebank>, std::vector<VocalNote>);

    /** Audio thread. Adds the voice for the timeline range starting at `startSeconds`
        into channels [0, numChannels), samples [startSample, startSample + numSamples). */
    void render (double startSeconds, double sampleRate, juce::AudioBuffer<float>&, int startSample, int numSamples) noexcept;

    struct Status
    {
        int phrases = 0, rendered = 0;
        juce::StringArray missing;     // lyrics the voicebank has no sound for
        bool isReady() const           { return rendered >= phrases; }
    };

    /** Any thread. */
    Status getStatus() const;

    /** Blocks until every phrase is rendered (or the timeout passes). Not on the message
        thread: finished phrases are published from it. */
    bool waitUntilReady (int timeoutMs) const;

    /** Called on the message thread when rendering progresses. */
    std::function<void()> onStatusChanged;

private:
    struct PhraseAudio
    {
        double offset = 0;  // audio start relative to the phrase's first note
        juce::AudioBuffer<float> audio;
        juce::StringArray missing;
    };

    struct Segment
    {
        double start = 0;   // timeline seconds of the first sample
        const PhraseAudio* audio = nullptr;
    };

    /** An immutable list of finished phrases, as the audio thread sees it. */
    struct Playlist
    {
        std::vector<Segment> segments; // sorted by start
        std::vector<std::shared_ptr<const PhraseAudio>> keepAlive;
    };

    /** Shared with render jobs, which can outlive this renderer. */
    struct Core
    {
        std::mutex lock;
        std::map<std::string, std::shared_ptr<const PhraseAudio>> done;
        std::map<std::string, std::shared_ptr<std::atomic<bool>>> pending; // key -> cancel flag
        TrackRenderer* owner = nullptr;
    };

    struct Wanted { std::string key; double start; Phrase phrase; };

    void handleAsyncUpdate() override;
    void publish();
    void retireOldPlaylists();
    static std::string keyFor (const Voicebank&, const Phrase&);

    juce::SharedResourcePointer<VocalEngine> engine;
    std::shared_ptr<Core> core = std::make_shared<Core>();
    std::shared_ptr<const Voicebank> voicebank;
    std::vector<Wanted> wanted;

    std::atomic<const Playlist*> current { nullptr };
    std::atomic<const Playlist*> inUse { nullptr };
    std::vector<std::unique_ptr<const Playlist>> playlists; // current and retired, owned here

    mutable std::mutex statusLock;
    Status status;
    mutable std::condition_variable readyCondition;

    JUCE_DECLARE_NON_COPYABLE (TrackRenderer)
};

} // namespace label::vocal
