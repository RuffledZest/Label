#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <atomic>
#include <cstdint>
#include <utility>

/** What Label and a plugin helper (LabelPluginHost) share, and the messages they send.

    Two channels, for two kinds of traffic:

    - The shared block (Shared, below) carries everything the audio thread touches: the audio in
      and out, MIDI, transport and parameter values. Each side only writes its own counters and
      reads the other's, with atomics, so neither ever waits for the other or takes a lock.

    - Messages (JUCE's child-process pipe) carry the rest, from normal threads: load a plugin,
      prepare it, save and restore its settings, show its window. Each request has an id and gets
      a reply with the same id.

    Audio flows one block behind: in block N Label writes its input and reads what the helper
    made from block N-1's, so the audio thread never waits for the other process (see
    docs/design-plugin-isolation.md). When rendering offline it does wait, since nothing is live,
    and the helper tells the plugin it is rendering offline (setOffline), so a plugin that renders
    ahead (Label Vocal, DiffSinger voices) finishes its audio instead of playing what is ready. */
namespace label::isolation
{

constexpr juce::uint32 magic = 0x4c61624c;  // "LabL"
constexpr int version = 7;  // 2: MIDI out; 3: setOffline; 4: parameter changes per block; 5: settings changed; 6: load; 7: keys

constexpr int maxChannels = 16;
constexpr int ringSamples = 1 << 15;         // per channel; far more than one block behind needs
constexpr int blockRing = 512;               // processBlock calls not yet taken by the helper
constexpr int midiRing = 4096;
constexpr int maxParameters = 16384;         // more than any plugin we know of; the rest aren't remote
constexpr int paramRing = 65536;             // parameter changes not yet taken by the helper

/** One processBlock call: where its audio and MIDI are, and the transport at its start. */
struct Block
{
    std::int64_t start = 0;                  // sample position (Label's own count since prepare)
    std::int32_t length = 0, playing = 0;
    std::int64_t midiBegin = 0, midiEnd = 0; // into the MIDI ring
    std::int64_t paramBegin = 0, paramEnd = 0; // into the parameter-change ring: applied before this block
    std::int64_t timeInSamples = 0;
    double bpm = 120, ppqPosition = 0, ppqBarStart = 0;
    std::int32_t numerator = 4, denominator = 4, looping = 0, recording = 0;
    double loopStartPpq = 0, loopEndPpq = 0;
};

struct MidiEvent
{
    std::int64_t time = 0;                   // sample position, same count as Block::start
    std::int32_t size = 0;
    std::uint8_t data[20] {};                // longer messages (big SysEx) aren't passed on
};

/** A parameter Label changed (automation, the mixer), to apply before the block that lists it:
    so a curve moves the plugin in step with the audio, not whenever the helper reads it. */
struct ParamChange
{
    std::int32_t index = 0;
    float value = 0;
};

/** One plugin parameter. `host` is Label's latest value: changes come as ParamChanges with each
    block, and the helper reads `host` only when it fell so far behind that the ring no longer
    holds the changes it missed. `plugin` is what the plugin reports when its own window changes
    it, with counters so Label can tell it happened. */
struct Parameter
{
    std::atomic<float> host { 0 }, plugin { 0 };
    std::atomic<std::uint32_t> changes { 0 }, gesturesBegun { 0 }, gesturesEnded { 0 };
};

/** The helper's side of a parameter's gestures (a drag in the plugin's own window): an end is
    passed on only while a begin is open, so gesturesEnded never runs ahead of gesturesBegun.
    Apple's Audio Unit views send ends without begins; Tracktion counts begins against ends, and
    one stray end left its count off for good (every later drag tripped its assertions). Any
    thread. */
struct GestureGate
{
    std::atomic<int> open { 0 };

    void begin() noexcept       { open.fetch_add (1); }

    /** True if this end closes a begin (pass it on); false for a stray one (drop it). */
    bool end() noexcept
    {
        auto now = open.load();
        while (now > 0 && ! open.compare_exchange_weak (now, now - 1)) {}
        return now > 0;
    }
};

/** Label's side: what to replay to Tracktion when the helper's counts for a parameter have moved
    (it looks every 30th of a second, so a whole gesture, or the end of one and the start of the
    next, can arrive at once). Around the value change: close the gesture still open if it ended
    and another began, begin one, and close it after the change if none is open any more. Tracktion
    sees at most one open gesture per parameter, always closed. Message thread. */
struct GestureReplay
{
    struct Steps { bool endFirst = false, begin = false, endAfter = false; };

    Steps step (std::uint32_t begun, std::uint32_t ended) noexcept
    {
        Steps s;
        const auto newBegin = begun != seenBegun, newEnd = ended != seenEnded;
        const auto stillOpen = begun != ended;   // the helper keeps ended <= begun (GestureGate)
        seenBegun = begun;
        seenEnded = ended;

        if (open && newEnd && newBegin)  { s.endFirst = true; open = false; }
        if (newBegin && ! open)          { s.begin = true; open = true; }
        if (open && ! stillOpen)         { s.endAfter = true; open = false; }
        return s;
    }

    /** A fresh helper counts from 0. True if a gesture was open: close it now (the helper that
        would have ended it is gone). */
    bool reset() noexcept
    {
        seenBegun = seenEnded = 0;
        return std::exchange (open, false);
    }

    bool open = false;
    std::uint32_t seenBegun = 0, seenEnded = 0;
};

struct Shared
{
    std::uint32_t magicNumber = 0;
    std::int32_t versionNumber = 0, numParameters = 0, unused = 0;

    // Written by Label.
    std::atomic<std::int64_t> blocksWritten { 0 };
    // Written by the helper.
    std::atomic<std::int64_t> blocksDone { 0 }, processed { 0 }; // processed: samples of output ready
    std::atomic<std::uint32_t> pluginChanges { 0 };             // any Parameter::changes moved
    std::atomic<std::int32_t> latencySamples { 0 };             // the plugin's own latency
    std::atomic<std::uint32_t> displayChanges { 0 };            // plugin said its programs/names changed
    std::atomic<std::uint32_t> settingsChanges { 0 };           // plugin said settings that aren't parameters changed
    std::atomic<std::int64_t> midiOutWritten { 0 };             // events in midiOut so far (before `processed` moves)
    std::atomic<float> load { 0 };                              // the plugin's time per block over how long a block lasts, smoothed

    Block blocks[blockRing];
    MidiEvent midi[midiRing];
    MidiEvent midiOut[midiRing];             // what the plugin sent out (arpeggiators, MIDI effects), in time order
    ParamChange paramChanges[paramRing];
    float in[maxChannels][ringSamples];
    float out[maxChannels][ringSamples];
    Parameter parameters[maxParameters];
};

static_assert (std::atomic<std::int64_t>::is_always_lock_free && std::atomic<float>::is_always_lock_free,
               "shared memory needs lock-free atomics");

constexpr size_t sharedBytes = sizeof (Shared);

//==============================================================================
// Messages: a ValueTree, written as binary.

inline juce::MemoryBlock encode (const juce::ValueTree& message)
{
    juce::MemoryOutputStream out;
    message.writeToStream (out);
    return out.getMemoryBlock();
}

inline juce::ValueTree decode (const juce::MemoryBlock& data)
{
    return juce::ValueTree::readFromData (data.getData(), data.getSize());
}

namespace ids
{
    #define LABEL_ISOLATION_ID(name) inline const juce::Identifier name { #name };
    LABEL_ISOLATION_ID (request)    // Label -> helper; property "id"
    LABEL_ISOLATION_ID (reply)      // helper -> Label; same "id", "error" if it failed
    LABEL_ISOLATION_ID (key)        // helper -> Label, unasked: a key pressed in the plugin's window (code, modifiers, character)
    LABEL_ISOLATION_ID (id)
    LABEL_ISOLATION_ID (type)
    LABEL_ISOLATION_ID (error)
    // request types
    LABEL_ISOLATION_ID (load)       // description (PluginDescription XML), memory, wake, sampleRate, blockSize, offline
    LABEL_ISOLATION_ID (prepare)    // sampleRate, blockSize
    LABEL_ISOLATION_ID (release)
    LABEL_ISOLATION_ID (getState)   // reply: state (MemoryBlock)
    LABEL_ISOLATION_ID (setState)   // state
    LABEL_ISOLATION_ID (parameterText)     // index, value -> text
    LABEL_ISOLATION_ID (parameterValue)    // index, text -> value
    LABEL_ISOLATION_ID (showEditor) // mainWindow: Label's, for its own to stay above
    LABEL_ISOLATION_ID (keyForTesting)     // code, modifiers: as if pressed in the plugin's window (tests only)
    LABEL_ISOLATION_ID (setOffline) // offline: the plugin renders offline (a bounce) or live (setNonRealtime)
    LABEL_ISOLATION_ID (crashForTesting)   // makes the helper crash (tests only)
    LABEL_ISOLATION_ID (editForTesting)    // index, value: as if moved in the plugin's window (tests only)
    LABEL_ISOLATION_ID (scan)       // format, file -> a "found" child per plugin (description XML)
    LABEL_ISOLATION_ID (hello)      // -> pid: the helper's process id (Label collects it once it ends)
    LABEL_ISOLATION_ID (pid)
    // fields
    LABEL_ISOLATION_ID (description)
    LABEL_ISOLATION_ID (mainWindow)
    LABEL_ISOLATION_ID (code)
    LABEL_ISOLATION_ID (modifiers)
    LABEL_ISOLATION_ID (character)
    LABEL_ISOLATION_ID (memory)
    LABEL_ISOLATION_ID (wake)
    LABEL_ISOLATION_ID (sampleRate)
    LABEL_ISOLATION_ID (blockSize)
    LABEL_ISOLATION_ID (offline)
    LABEL_ISOLATION_ID (state)
    LABEL_ISOLATION_ID (index)
    LABEL_ISOLATION_ID (value)
    LABEL_ISOLATION_ID (text)
    LABEL_ISOLATION_ID (name)
    LABEL_ISOLATION_ID (inputs)
    LABEL_ISOLATION_ID (outputs)
    LABEL_ISOLATION_ID (acceptsMidi)
    LABEL_ISOLATION_ID (producesMidi)
    LABEL_ISOLATION_ID (hasEditor)
    LABEL_ISOLATION_ID (tailSeconds)
    LABEL_ISOLATION_ID (latency)
    LABEL_ISOLATION_ID (parameter)  // child of a load reply, one per parameter
    LABEL_ISOLATION_ID (label)
    LABEL_ISOLATION_ID (defaultValue)
    LABEL_ISOLATION_ID (steps)
    LABEL_ISOLATION_ID (discrete)
    LABEL_ISOLATION_ID (boolean)
    LABEL_ISOLATION_ID (automatable)
    LABEL_ISOLATION_ID (paramId)
    LABEL_ISOLATION_ID (format)
    LABEL_ISOLATION_ID (file)
    LABEL_ISOLATION_ID (found)
    #undef LABEL_ISOLATION_ID
}

/** The id the helper's command line carries (juce::ChildProcessWorker). */
inline const char* commandLineId = "label-plugin-host";

/** How long either side may hear nothing from the other before it takes it for dead. Long: each
    says it is there once a second from a low-priority thread, and on a busy PC (or one short of
    memory) that can stall for many seconds in a plugin that is fine. A crash doesn't wait for this:
    Label asks the system whether the process has ended. */
constexpr int silenceTimeoutMs = 30000;

} // namespace label::isolation
