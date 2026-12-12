#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

/** A vocal track's stand-in sound for notes played live (a MIDI keyboard, musical typing): a voice
    can't sing a note before it's been rendered, so a soft tone plays instead, the same one that
    stands in for a slow audition (VocalRenderer). What's recorded is the notes; they sing like any
    others once there.

    Plain terms: a tiny synthesizer with eight voices made up front. noteOn/noteOff/render run on
    the audio thread and never allocate or lock. Which MIDI messages are "live" is decided by
    their source: Tracktion stamps each message with the device it came from, and the session
    lists the MIDI input devices' sources here (setLiveSources), so a vocal clip's own notes
    (which reach the plugin as MIDI too) don't sound twice. */
namespace label::vocal
{

class LiveTone
{
public:
    void noteOn (int pitch, float velocity) noexcept;
    void noteOff (int pitch) noexcept;
    void allNotesOff() noexcept;

    /** Adds the tone to every channel of the buffer. */
    void render (juce::AudioBuffer<float>&, int start, int count, double sampleRate) noexcept;

    /** How many notes are sounding (held, or fading out). */
    int sounding() const noexcept;

    static constexpr int voiceCount = 8;

    /** The MIDI sources (Tracktion's MPESourceIDs) of the MIDI input devices. Message thread;
        read on the audio thread with isLiveSource. */
    static void setLiveSources (const std::vector<uint32_t>&);
    static bool isLiveSource (uint32_t) noexcept;

private:
    struct Voice
    {
        int pitch = -1;
        double phase = 0;
        double level = 0;     // envelope, 0..1
        double gain = 0;      // from velocity
        bool held = false;
        uint64_t age = 0;     // to take the oldest voice when all are busy
    };

    std::array<Voice, voiceCount> voices;
    uint64_t counter = 0;
};

} // namespace label::vocal
