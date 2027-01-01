#pragma once

#include "vocal/utau/Synthesizer.h"
#include "vocal/core/PhraseSinger.h"
#include "vocal/core/RenderQueue.h"
#include "vocal/core/SincResampler.h"
#include "vocal/core/SungStore.h"
#include "vocal/diffsinger/Voice.h"
#include "voicehost/VoiceHost.h"
#include <juce_events/juce_events.h>
#include <condition_variable>
#include <set>

namespace label::vocal
{

/** A voice's colours for the UI: { speaker, name } each, its first one first, and which it sings in when
    `speaker` was chosen (one it doesn't have is its first). None and void for a voice with one or none. */
struct ColourList { juce::Array<juce::var> list; juce::var sung; };
ColourList describeColours (const diffsinger::Voice*, const juce::String& speaker);

/** The languages a voice names, for the UI ("en", "ja", "zh"): only those a track can be set to. */
juce::Array<juce::var> describeLanguages (const diffsinger::Voice*);

/** What all vocal tracks share: the render threads, the voice analysis cache and the
    loaded voicebanks. One per app, held through juce::SharedResourcePointer. */
class VocalEngine
{
public:
    VocalEngine();
    ~VocalEngine();

    /** Renders these phrases on worker threads, each when its turn comes (see RenderQueue). Any thread. */
    void renderWhenDue (std::vector<RenderQueue::Phrase>);
    /** Any thread. Phrases from here on are rendered first. */
    void setPlayhead (double seconds) noexcept  { queue.setPlayhead (seconds); }
    /** One thread for auditions, so a note sung while dragging never waits behind phrase renders. */
    juce::ThreadPool& getAuditionPool()         { return auditionPool; }
    AnalysisCache& getAnalysis()                { return analysis; }

    /** The voicebank in this folder, loaded once and shared (reloaded if its oto.ini changed).
        nullptr and a reason in `error` if it isn't a voicebank. */
    std::shared_ptr<const Voicebank> getVoicebank (const juce::File& folder, juce::String& error);

    /** True if the folder holds a DiffSinger voice rather than a UTAU voicebank. Cached, and
        checked again when its character.yaml or dsconfig.yaml changes (it runs on every update). */
    bool isDiffSinger (const juce::File& folder);

    /** The sounds a voice can sing, for the Vocal Editor's sound picker:
        { "kind": "utau", "sounds": [alias, ...] } for a UTAU voicebank (oto.ini order),
        { "kind": "diffsinger", "sounds": [phoneme, ...] } for a DiffSinger voice (its phonemes for
        the lyrics language, without a language prefix, vowels and then the rest, each A-Z),
        { "kind": "none", "sounds": [] } otherwise; "error" if it can't load. */
    juce::var describeSounds (const juce::File& folder, const juce::String& language = "ja");

    /** The DiffSinger voice in this folder, for a lyrics language ("en", "ja": it picks the
        voice's dictionary), loaded once and shared (reloaded if its dsconfig.yaml changed).
        nullptr and the reason in `error` if it can't be loaded. Its models aren't opened: that
        happens in the voice helper when a track first sings (M6 step 5). */
    std::shared_ptr<const diffsinger::Voice> getDiffSingerVoice (const juce::File& folder, const juce::String& language,
                                                                 juce::String& error);

    /** The colour asked for as a song keeps it (empty for the voice's first), in `speaker`. Returns why
        not, if the voice in this folder doesn't have it. */
    juce::String chooseColour (const juce::File& folder, const juce::String& language, const juce::String& asked, juce::String& speaker);

    /** The voice helper that runs DiffSinger's models (M6 step 2). It starts only when a request
        needs it, so a song without DiffSinger voices never starts it. Worker threads only. */
    voicehost::VoiceHost& getVoiceHost()        { return voiceHost; }

    /** The folder DiffSinger voices find their vocoders in (the user's setting). Any thread. */
    void setVocodersFolder (const juce::File&);
    juce::File getVocodersFolder() const;

    /** The quality DiffSinger phrases are rendered at: draft while editing, full while exporting
        (Session::startExport). Any thread. */
    void setRenderQuality (RenderQuality q) noexcept     { quality = q; }
    RenderQuality getRenderQuality() const noexcept      { return quality.load(); }

    /** Auditions sung by a voice that sings slowly (DiffSinger), kept by what was sung (voice,
        pitch, lyric, length): dragging a note back over pitches it already passed plays them at
        once. The most recent `maxKeptAuditions` are kept. Any thread. */
    std::shared_ptr<const juce::AudioBuffer<float>> findAudition (const std::string& key);
    void keepAudition (const std::string& key, std::shared_ptr<const juce::AudioBuffer<float>>);
    static constexpr size_t maxKeptAuditions = 128;

    /** Where slow voices' phrases are kept between runs; none until it is set. Any thread. */
    void setSungStore (std::shared_ptr<SungStore>);
    std::shared_ptr<SungStore> getSungStore() const;

    /** The render threads' priority, read when the engine is made: low, so audio, the window and a
        busy host go first. The unit tests raise it: with every core taken (CI runs four test
        programs at once), Windows hardly runs low-priority threads, and tests that wait for a
        render ran out of time by luck. */
    static inline juce::Thread::Priority renderPriority = juce::Thread::Priority::low;

private:
    RenderQueue queue;
    std::unique_ptr<RenderThreads> threads;
    juce::ThreadPool auditionPool;
    AnalysisCache analysis;

    struct Loaded { std::shared_ptr<const Voicebank> bank; juce::Time otoTime; };
    std::mutex banksLock;
    std::map<juce::String, Loaded> banks;

    struct Kind { juce::Time characterTime, configTime; bool diffSinger = false; };
    std::map<juce::String, Kind> kinds;

    struct LoadedVoice { std::shared_ptr<const diffsinger::Voice> voice; juce::Time configTime; };
    std::map<juce::String, LoadedVoice> voices; // by folder + language

    voicehost::VoiceHost voiceHost;
    mutable std::mutex settingsLock;
    juce::File vocodersFolder;
    std::shared_ptr<SungStore> sungStore;
    std::atomic<RenderQuality> quality { RenderQuality::draft };

    std::mutex auditionsLock;
    std::list<std::pair<std::string, std::shared_ptr<const juce::AudioBuffer<float>>>> auditions; // most recent first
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

    /** Message thread. What to sing and how (the track's curves and auto-pitch strength);
        starts rendering whatever isn't cached. */
    void setScore (std::shared_ptr<const PhraseSinger>, std::vector<VocalNote>, const Expression& = {},
                   RenderQuality = RenderQuality::full);

    /** Some of a track's notes and the voice that sings them (a clip can have its own voice).
        A null singer sings nothing. */
    struct Part
    {
        std::shared_ptr<const PhraseSinger> singer;
        std::vector<VocalNote> notes;
        RenderQuality quality = RenderQuality::full;
    };

    /** Message thread. The same, for a track sung by several voices: each part's notes are split
        into phrases on their own, so a phrase never mixes voices, and parts that overlap in time
        are heard together. */
    void setScore (std::vector<Part>, const Expression& = {});

    /** The same, for a UTAU voicebank. */
    void setScore (std::shared_ptr<const Voicebank>, std::vector<VocalNote>, const Expression& = {});

    /** Audio thread. Adds the voice for the timeline range starting at `startSeconds`
        into channels [0, numChannels), samples [startSample, startSample + numSamples). */
    void render (double startSeconds, double sampleRate, juce::AudioBuffer<float>&, int startSample, int numSamples) noexcept;

    /** A phrase with nothing to play: still to be rendered, or one the voice couldn't sing. */
    struct Silence
    {
        double start = 0, end = 0;      // its notes, timeline seconds
        bool failed = false;
        bool operator== (const Silence&) const = default;
    };

    /** A list of them as the UI gets it: flat [start, end, failed (0 or 1), ...]. */
    static juce::Array<juce::var> toVar (const std::vector<Silence>&);

    /** Recordings that can't be used, as the UI gets them: [{ lyric, file (its path) }, ...]. */
    static juce::Array<juce::var> toVar (const std::vector<UnplayableSound>&);

    struct Status
    {
        int phrases = 0, rendered = 0;
        juce::StringArray missing;     // lyrics the voicebank has no sound for
        std::vector<UnplayableSound> unplayable;    // recordings of the voicebank that can't be used (silent)
        juce::String problem;          // why a phrase couldn't be sung (it stays silent; retried after a while)
        std::vector<Silence> silent;   // in song order; a phrase whose draft plays isn't one
        int generation = 0;            // changes whenever the rendered audio does (see getView)
        bool isReady() const           { return rendered >= phrases; }
    };

    /** Any thread. */
    Status getStatus() const;

    /** Blocks until every phrase is rendered (or the timeout passes). Not on the message
        thread: finished phrases are published from it. */
    bool waitUntilReady (int timeoutMs) const;

    /** Blocks until every phrase is rendered, for as long as rendering gets somewhere: gives up
        only when nothing has changed (no phrase finished) for `stallMs`. A busy PC slows rendering
        down without stopping it, so a bounce should wait for it; only a stuck render shouldn't be
        waited for. Not on the message thread: finished phrases are published from it. */
    bool waitWhileRendering (int stallMs) const;

    /** Called on the message thread when rendering progresses. */
    std::function<void()> onStatusChanged;

    /** Which voicebank sound each rendered note starts, by VocalNote::source. */
    struct NotePhoneme
    {
        int source = -1;
        juce::String alias;     // empty: the bank had nothing for the lyric
        double begin = 0;       // timeline seconds where the sound starts (before its note)
        double overlap = 0;     // seconds it crossfades with the sound before
        int wordSource = -1;    // DiffSinger: the source of its word's first note; -1 for UTAU
    };

    /** Message thread. The phonemes of every rendered phrase. */
    const std::vector<NotePhoneme>& getPhonemes() const     { return phonemes; }

    /** Message thread. What the Vocal Editor draws for the rendered phrases, as float32s:

            [0] format version (1)
            [1] number of phrases
            then per phrase: [start (timeline seconds), frames], followed by `frames` x 4 values:
                base pitch, sung pitch (MIDI note numbers), waveform min, max (-1..1)

        one frame every framePeriodMs from start. */
    juce::MemoryBlock getView() const;

    /** Message thread. Sings one note on its own, right away, while the song is stopped
        (the piano roll's feedback while placing and dragging notes): `notes` is the note
        (auditionPhrase), or the sounds it became (English on a UTAU bank, singerFor). A newer
        audition replaces one still playing.

        A singer that sings slowly (DiffSinger, Vocal Pro step 5) sings at RenderQuality::audition,
        and what it sang is kept (VocalEngine::findAudition), so a note heard once plays at once
        the next time. If it isn't ready after `toneAfterMs`, a soft tone at the note's pitch
        plays instead, so a drag never waits; the voice's audition, when it comes, is kept for
        next time but not played over the tone. */
    void audition (std::shared_ptr<const PhraseSinger>, Phrase notes);
    void stopAudition();
    static constexpr int toneAfterMs = 300;

    /** The same, for a UTAU voicebank (the note as it is). */
    void audition (std::shared_ptr<const Voicebank>, int pitch, const juce::String& lyric, double seconds);

    /** Audio thread, while stopped: adds the current audition, if any. */
    void renderAudition (double sampleRate, juce::AudioBuffer<float>&, int startSample, int numSamples) noexcept;

private:
    struct PhraseAudio
    {
        double offset = 0;  // audio start relative to the phrase's first note
        juce::AudioBuffer<float> audio;
        juce::StringArray missing;
        std::vector<UnplayableSound> unplayable;
        juce::String error;                         // why it couldn't be sung (then no audio)
        RenderQuality quality = RenderQuality::full;
        double failedAt = 0;                        // juce::Time::getMillisecondCounterHiRes() of that failure
        std::vector<SungPhoneme> phonemes;          // begin relative to the phrase's first note
        std::vector<float> basePitch, pitch, peaks; // per frame from the audio start (peaks: min, max)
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

        int auditionRequested = 0;                     // the newest audition asked for
        std::unique_ptr<juce::AudioBuffer<float>> auditionReady; // its audio, once rendered
        int auditionReadyId = 0;
        /** A slow audition that wasn't ready in time: play a tone for it (pitch, seconds). */
        int auditionToneId = 0, auditionTonePitch = 60;
        double auditionToneSeconds = 0;
    };

    struct Wanted
    {
        std::string key;
        double start;
        Phrase phrase;
        Expression expression;
        std::shared_ptr<const PhraseSinger> singer;
        RenderQuality quality = RenderQuality::full;
    };

    struct AuditionClip
    {
        int id = 0;
        juce::AudioBuffer<float> audio;
    };

    void handleAsyncUpdate() override;
    void publish();
    void retireOldPlaylists();
    void takeAudition();
    static std::string keyFor (const juce::String& singerIdentity, const Phrase&, const Expression&);

    juce::SharedResourcePointer<VocalEngine> engine;
    std::shared_ptr<Core> core = std::make_shared<Core>();
    std::vector<Wanted> wanted;

    std::atomic<const Playlist*> current { nullptr };
    std::atomic<const Playlist*> inUse { nullptr };
    std::vector<std::unique_ptr<const Playlist>> playlists; // current and retired, owned here
    std::vector<NotePhoneme> phonemes;
    int generation = 0;

    // Auditions use the same hand-over as playlists: the message thread swaps a pointer,
    // the audio thread marks the one it reads, old ones are deleted when unmarked.
    std::atomic<const AuditionClip*> auditionNext { nullptr };
    std::atomic<const AuditionClip*> auditionInUse { nullptr };
    std::vector<std::unique_ptr<const AuditionClip>> auditionClips;
    int auditionLiveId = 0;          // message thread: the audition whose clip (voice or tone) was handed over last
    int auditionPlayingId = 0;       // audio thread only
    const SincResampler& resampler;  // the voice rate to the device's
    double auditionPosition = 0;     // audio thread only: samples into the clip (voice rate)

    mutable std::mutex statusLock;
    Status status;
    mutable std::condition_variable readyCondition;

    JUCE_DECLARE_NON_COPYABLE (TrackRenderer)
};

} // namespace label::vocal
