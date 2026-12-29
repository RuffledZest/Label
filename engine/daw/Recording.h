#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** Recording audio into tracks.

    Tracktion Engine does the recording itself: each audio input (a microphone, or a pair of
    channels on an interface) is a WaveInputDevice; a track that has an input assigned and is
    armed records from it when the transport records, and Tracktion streams the take to a WAV
    file on its own writer thread (the audio thread only copies into a buffer). This file adds
    what Label needs on top:

    - Takes go into the song's audio/ folder, so the .label bundle stays self-contained.
    - Each track picks its input and can be armed; arming is never saved, so a song never opens
      ready to record over something.
    - A take survives a crash. While recording, a small journal next to the recovery snapshot
      lists every take file and its track. JUCE's WAV writer only fills in the header's sizes
      when it closes the file, so a take cut off by a crash says it holds no audio although
      the audio is on disk; recovery repairs the header and puts the take back on its track.
*/
namespace recording
{
    /** The file a new take on this track goes into: "<track> Take <n>" in the song's audio/ folder, the
        first number that is free. (Tracktion's own way, a pattern, also takes the characters a file name
        can't have out of the folders above it: a song called "Demo #3" recorded into a "Demo 3" beside it.) */
    juce::File fileForTake (te::Track&, const juce::String& extension);

    //==============================================================================
    /** True if the audio device has an input open (a microphone or an interface's inputs). */
    bool hasOpenInput (te::Engine&);

    /** How many minutes `inputs` stereo inputs can record at `sampleRate` (24 bits, as Label records) before
        Tracktion stops them, which it does with less than 50 MB left on the disk. */
    double minutesLeft (juce::int64 bytesFree, int inputs, double sampleRate);

    /** The audio inputs a track can record from: [{ id, name, channels }]. Empty while no input
        device is open: Tracktion lists placeholder inputs even then, and they record silence. */
    juce::var describeInputs (te::Edit&);

    /** The id of the input assigned to the track, or "" for none. */
    juce::String inputOf (te::AudioTrack&);

    /** Assigns an input to the track ("" removes it). Each track has at most one input, and
        an input feeds one track at a time: assigning it here takes it from any other track.
        Returns false if no such input exists. */
    bool setInput (te::AudioTrack&, const juce::String& inputId);

    bool isArmed (te::AudioTrack&);

    /** Arms (or disarms) the track's input. False if the track has no input. */
    bool setArmed (te::AudioTrack&, bool armed);

    /** Whether the track plays its input live while armed (the default) or stays silent
        (for singers who monitor through their interface). */
    bool isMonitoring (te::AudioTrack&);
    void setMonitoring (te::AudioTrack&, bool on);

    //==============================================================================
    /** One take being recorded. */
    struct Take
    {
        int track = -1; // position among the song's audio tracks (ids aren't kept across a reopen)
        juce::File file;
    };

    /** The journal of takes in progress (in Label's recovery folder). */
    juce::File journalFile();
    juce::Result writeJournal (const std::vector<Take>&);
    std::vector<Take> readJournal();
    void clearJournal();

    /** Makes a WAV file's header cover all the audio actually in it (a take cut off by a crash
        says it holds none). Leaves a file that is already right untouched. Returns the number of
        sample frames the file now holds, or an error if it isn't a WAV file this can repair. */
    juce::Result repairWav (const juce::File&, juce::int64& framesOut);

    /** Whether this is a WAV file such a crash cut off (its header says it holds no audio, but audio
        follows): JUCE's reader takes that audio for more header and can crash on it, so nothing may
        open the file with it before repairWav. Only reads. */
    bool isCutOff (const juce::File&);

    /** Whether a WAV file's header is wrong about how much audio follows: cut off (above), or claiming
        more than the file holds (one streamed by another program, or half copied), which would play as
        hours of silence. Only reads. */
    bool hasWrongLength (const juce::File&);

    /** Copies such a file into `folder` and repairs the copy: the file itself is someone else's and stays
        as it is. Returns the copy, or no file if it couldn't be made or holds no audio. */
    juce::File mendedCopy (const juce::File&, const juce::File& folder);

    /** Puts a take back on its track after a crash: repairs the file and adds it as a clip where
        it was recorded (its start time is stored in the file). Returns the clip, or nullptr. */
    te::WaveAudioClip* restoreTake (te::Edit&, const Take&, juce::String& error);
}

} // namespace label
