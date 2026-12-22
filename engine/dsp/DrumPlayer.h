#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

/** The part of Label's drum sampler that makes the sound: a kit of pads, each a recording in
    memory, played by notes. It knows nothing of songs, files or Tracktion (daw/DrumSampler does),
    so it can be tested alone.

    Plain terms: a hit starts a "voice", a reader that walks through the pad's recording. Hits
    overlap (a cymbal rings on under the next one) up to maxVoices. */
namespace label::drums
{

/** A recording in memory, already at the rate it is played at. */
struct Sample
{
    std::vector<float> left, right; // the same length

    int length() const noexcept { return (int) left.size(); }
};

struct Pad
{
    int note = -1;                          // the MIDI note that plays it
    std::shared_ptr<const Sample> sample;   // null: silent
    float gain = 1.0f;                      // linear
    float pan = 0.0f;                       // -1 left ... 1 right (a balance: the middle leaves both sides as they are)
    float semitones = 0.0f;
    float decaySeconds = 0.0f;              // how long it takes to fall by 60 dB; 0: the recording as it is
    int choke = 0;                          // a hit stops the other pads of its group (0: none)
    bool oneShot = true;                    // plays to its end however short the note is
};

/** A set of pads as the audio thread reads it: never changed once handed over. */
struct Kit
{
    std::vector<Pad> pads;
    std::array<int, 128> padOfNote {};      // index in pads, -1 none; filled by Player::setKit
    juce::uint32 generation = 0;            // set by Player::setKit
};

/** Plays a kit. setKit() and prepare() are for the message thread, the rest for the audio thread,
    which never allocates, locks or frees: a new kit is handed over through one atomic pointer, and
    the message thread frees an old one only once the audio thread says no voice reads it. */
class Player
{
public:
    static constexpr int maxVoices = 48;        // sounding at once
    static constexpr int maxFading = 16;        // besides those, ones let go of and nearly over

    Player();

    /** Sets the rate and silences everything. Never while render() may run. */
    void prepare (double sampleRate);

    /** Hands over a new kit. Hits still sounding finish with the one they started with. */
    void setKit (std::unique_ptr<Kit>);

    /** Asks for every voice to fade out quickly (any thread). */
    void stopAll() noexcept                         { stopAsked.store (true, std::memory_order_release); }

    /** Call at the start of each block, before its notes: takes up a new kit and a stop. */
    void beginBlock() noexcept;
    void noteOn (int note, float velocity, float extraSemitones) noexcept;
    void noteOff (int note) noexcept;
    /** Lets go of every held note (one-shots play on). */
    void releaseAll() noexcept;
    void fadeAll() noexcept;
    /** Adds the next `count` frames to two channels. */
    void render (float* left, float* right, int count) noexcept;
    /** Call at the end of each block: says which kits are still read. */
    void endBlock() noexcept;

    /** Forgets every voice at the next block, at once (nothing plays: the instrument was off). Any thread. */
    void clear() noexcept                           { clearAsked.store (true, std::memory_order_release); }

    int soundingVoices() const noexcept;
    int kitsHeld() const noexcept                   { return (int) kits.size(); }

private:
    struct Voice
    {
        const Sample* sample = nullptr;     // null: free
        juce::uint32 generation = 0;        // the kit that keeps the sample alive
        double position = 0, speed = 1;
        float left = 0, right = 0;          // gains
        float decay = 1, level = 1;         // level falls by `decay` each frame
        float fade = 1, fadeStep = 0;       // fadeStep > 0: fading out, over at 0
        int note = -1, choke = 0;
        bool oneShot = true;
        juce::uint32 age = 0;
    };

    void fadeOut (Voice&, double seconds) noexcept;
    Voice& voiceForHit() noexcept;

    double rate = 44100.0;
    std::array<Voice, maxVoices + maxFading> voices;
    juce::uint32 hits = 0;
    const Kit* current = nullptr;           // audio thread

    std::atomic<const Kit*> published { nullptr };
    std::atomic<juce::uint32> oldestInUse { 0 };
    std::atomic<bool> stopAsked { false }, clearAsked { false };
    std::vector<std::unique_ptr<Kit>> kits; // message thread: every kit not freed yet, oldest first
    juce::uint32 generations = 0;

    JUCE_DECLARE_NON_COPYABLE (Player)
};

} // namespace label::drums
