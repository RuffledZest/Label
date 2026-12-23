#pragma once

#include "dsp/DrumPlayer.h"
#include "dsp/Handover.h"

/** The part of Label's sampler that makes the sound: one recording in memory, played over the
    keyboard, higher notes faster. It knows nothing of songs, files or Tracktion (dsp/Sampler does),
    so it can be tested alone. */
namespace label::sampler
{

/** The recording and which part of it plays, as the audio thread reads it: never changed once
    handed over. Positions are frames of the sample; prepared() puts them in order. */
struct Sound
{
    std::shared_ptr<const drums::Sample> sample;    // null: silent
    int root = 60;                                  // the note that plays it as recorded
    int start = 0, end = 0;
    int loopStart = 0, loopEnd = 0;                 // loopEnd 0: no loop
    int crossfade = 0;                              // frames before loopEnd that blend into the loop's start
    bool oneShot = false;                           // plays to its end however short the note is
    juce::uint32 generation = 0;                    // set by the hand-over
};

/** A sound whose region and loop fit its recording. `loopStart`/`loopEnd` 0, 0: no loop. */
std::unique_ptr<Sound> prepared (std::shared_ptr<const drums::Sample>, int root, int start, int end,
                                 int loopStart, int loopEnd, bool oneShot, double sampleRate);

/** How notes sound just now, read from the parameters at each block. Seconds; decay and release are
    how long a fall by 60 dB takes. */
struct Shape
{
    float attack = 0, decay = 0.5f, sustain = 1.0f, release = 0.1f;
    float semitones = 0;
};

/** Plays a Sound with up to maxVoices notes at once. setSound() and prepare() are for the message
    thread, the rest for the audio thread, which never allocates, locks or frees. */
class Player
{
public:
    static constexpr int maxVoices = 32;
    static constexpr int maxFading = 8;         // besides those, notes let go of for a new one and nearly over
    static constexpr float bendRange = 2.0f;    // semitones either way

    /** Sets the rate and silences everything. Never while render() may run. */
    void prepare (double sampleRate);
    /** Hands over another sound. Notes still sounding finish with the one they started with. */
    void setSound (std::unique_ptr<Sound> s)        { sounds.publish (std::move (s)); }
    int soundsHeld() const noexcept                 { return sounds.versionsKept(); }

    /** Asks for every note to fade out quickly (any thread). */
    void stopAll() noexcept                         { stopAsked.store (true, std::memory_order_release); }
    /** Forgets every note at the next block, at once (nothing plays: the instrument was off). Any thread. */
    void clear() noexcept                           { clearAsked.store (true, std::memory_order_release); }

    /** Call at the start of each block, before its notes. */
    void beginBlock (const Shape&) noexcept;
    void noteOn (int note, float velocity) noexcept;
    void noteOff (int note) noexcept;
    void pedal (bool down) noexcept;
    /** -1 ... 1 */
    void bend (float amount) noexcept               { bendAmount = amount; tune(); }
    /** Lets go of every held note, pedal or not (one-shots play on). */
    void releaseAll() noexcept;
    void fadeAll() noexcept;
    /** Playback stopped or moved: held notes are let go of, one-shots cut short, the pitch wheel centred. */
    void jumped() noexcept;
    /** Adds the next `count` frames to two channels. */
    void render (float* left, float* right, int count) noexcept;
    void endBlock() noexcept;

    int soundingVoices() const noexcept;

private:
    enum class Stage { attack, hold, release };

    struct Voice
    {
        const Sound* sound = nullptr;   // null: free (kept alive by the hand-over)
        double position = 0, speed = 1;
        float gain = 0, level = 0;
        float entry = 1;                // up from 0 over the first frames
        float fade = 1, fadeStep = 0;   // fadeStep > 0: cut short, over at 0
        Stage stage = Stage::attack;
        int note = -1;
        bool pedalled = false;          // its key is up, the pedal holds it
        juce::uint32 age = 0;
    };

    void tune() noexcept;
    double speedOf (const Voice&) const noexcept;
    void fadeOut (Voice&) noexcept;
    Voice& voiceForNote() noexcept;

    double rate = 44100.0;
    std::array<Voice, maxVoices + maxFading> voices;
    juce::uint32 notes = 0;
    const Sound* current = nullptr;
    Shape shape;
    float attackStep = 1, decayFactor = 0, releaseFactor = 0;
    float bendAmount = 0;
    bool pedalDown = false;

    Handover<Sound> sounds;
    std::atomic<bool> stopAsked { false }, clearAsked { false };
};

} // namespace label::sampler
