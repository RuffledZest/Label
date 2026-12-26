#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

/** What Label and the voice helper (LabelVoiceHost) say to each other (M6 step 2).

    DiffSinger voices run in a helper process, as plugins do since M5 step 5, so a model that
    crashes ends the helper and not Label. Unlike the plugin helper, nothing here touches the audio
    thread: phrases are rendered on Label's worker threads and only finished audio is played. So
    there is no shared memory, only messages through JUCE's child-process pipe: each request has an
    id and gets a reply with the same id. Big data (a phrase's inputs, its audio) travels as binary
    blobs inside the message; the pipe moves several MB in milliseconds (VoiceHostTests measures it).

    Messages are ValueTrees, written as binary. */
namespace label::voicehost
{

constexpr int version = 1;

/** The id the helper's command line carries (juce::ChildProcessWorker). */
inline const char* commandLineId = "label-voice-host";

/** How long either side may hear nothing from the other before it takes it for dead. Long, as for
    plugins' helpers (isolation/Protocol.h): singing keeps every core busy, and the low-priority
    thread that says "still here" can wait many seconds for its turn. Label notices a crash by
    asking the system whether the process has ended, not by this. */
constexpr int silenceTimeoutMs = 30000;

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
    #define LABEL_VOICEHOST_ID(name) inline const juce::Identifier name { #name };
    LABEL_VOICEHOST_ID (request)          // Label -> helper; property "id"
    LABEL_VOICEHOST_ID (reply)            // helper -> Label; same "id", "error" if it failed
    LABEL_VOICEHOST_ID (id)
    LABEL_VOICEHOST_ID (type)
    LABEL_VOICEHOST_ID (error)
    // request types
    LABEL_VOICEHOST_ID (hello)            // reply: version, pid
    LABEL_VOICEHOST_ID (echo)             // data -> the same data (tests; measures the pipe)
    LABEL_VOICEHOST_ID (load)             // voice (folder), language -> name; the voice stays loaded
    LABEL_VOICEHOST_ID (unload)           // voice, language: frees it
    LABEL_VOICEHOST_ID (loaded)           // reply: a "voice" child per loaded voice (tests)
    LABEL_VOICEHOST_ID (sing)             // voice, language, speaker, vocoders, acousticSteps, pitchSteps, depth; "note" and "curve"
                                          // children -> audio, sampleRate, start, frameSeconds, pitch, basePitch,
                                          // "phone" and "unrecognised" children, seconds* (time per model)
    LABEL_VOICEHOST_ID (run)              // model (file), a "tensor" child per input -> a "tensor" child per output
    LABEL_VOICEHOST_ID (forget)           // model: frees its memory
    LABEL_VOICEHOST_ID (onnx)             // -> ortVersion, telemetryVariable, telemetryEventsOff (tests, About)
    LABEL_VOICEHOST_ID (crashForTesting)  // the helper crashes, as a broken model would
    LABEL_VOICEHOST_ID (hangForTesting)   // the helper stops answering that request, as a stuck model would
    // fields
    LABEL_VOICEHOST_ID (version)
    LABEL_VOICEHOST_ID (pid)
    LABEL_VOICEHOST_ID (data)
    LABEL_VOICEHOST_ID (voice)
    LABEL_VOICEHOST_ID (language)
    LABEL_VOICEHOST_ID (speaker)          // the voice colour, for a voice with several; absent: the first
    LABEL_VOICEHOST_ID (name)
    LABEL_VOICEHOST_ID (model)
    LABEL_VOICEHOST_ID (tensor)           // name, dtype ("float", "int64", "bool"), shape ("1,3"), data (raw, little-endian)
    LABEL_VOICEHOST_ID (dtype)
    LABEL_VOICEHOST_ID (shape)
    LABEL_VOICEHOST_ID (ortVersion)
    LABEL_VOICEHOST_ID (telemetryVariable)
    LABEL_VOICEHOST_ID (telemetryEventsOff)
    LABEL_VOICEHOST_ID (vocoders)         // the user's vocoders folder
    LABEL_VOICEHOST_ID (acousticSteps)
    LABEL_VOICEHOST_ID (pitchSteps)
    LABEL_VOICEHOST_ID (depth)
    LABEL_VOICEHOST_ID (strength)         // the track's Auto pitch (0..2): the pitch model's expressiveness, 0..1
    LABEL_VOICEHOST_ID (note)             // start, end (timeline seconds), pitch (MIDI), lyric, sounds?
    LABEL_VOICEHOST_ID (sounds)           // the note's sound edits as JSON (vocal::writeSoundEdits' "sounds"); optional
    LABEL_VOICEHOST_ID (start)
    LABEL_VOICEHOST_ID (end)
    LABEL_VOICEHOST_ID (pitch)
    LABEL_VOICEHOST_ID (lyric)
    LABEL_VOICEHOST_ID (curve)            // param ("pitch", "gender", ...), data: (seconds, value) pairs as doubles
    LABEL_VOICEHOST_ID (param)
    LABEL_VOICEHOST_ID (audio)            // float32 samples
    LABEL_VOICEHOST_ID (sampleRate)
    LABEL_VOICEHOST_ID (frameSeconds)
    LABEL_VOICEHOST_ID (basePitch)
    LABEL_VOICEHOST_ID (phone)            // symbol, start, end, note (shown under), word (its word's first note)
    LABEL_VOICEHOST_ID (symbol)
    LABEL_VOICEHOST_ID (word)
    LABEL_VOICEHOST_ID (unrecognised)     // note, text
    LABEL_VOICEHOST_ID (text)
    LABEL_VOICEHOST_ID (secondsDuration)
    LABEL_VOICEHOST_ID (secondsPitch)
    LABEL_VOICEHOST_ID (secondsAcoustic)
    LABEL_VOICEHOST_ID (secondsVocoder)
    #undef LABEL_VOICEHOST_ID
}

} // namespace label::voicehost
