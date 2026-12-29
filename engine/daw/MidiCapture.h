#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <tracktion_engine/tracktion_engine.h>
#include <vector>

/** Capture MIDI: keeps what was played on the MIDI inputs (keyboards and musical typing) whether or
    not Label was recording, so a good take played without pressing Record isn't lost. Edit →
    Capture MIDI (Shift+R) turns the latest take into a MIDI clip on the tracks that play MIDI.

    Plain terms: the Recorder listens to Tracktion's merged MIDI input in the open song (as a
    "consumer" of its input instance, the same feed recording uses) and writes down each note with
    the moment it was played and where the song was then. The latest take is the notes of the last
    stretch of playing:
    - played while the song played: the notes since it last started, at the song positions they
      were played at (a loop's later passes land on top of the earlier ones);
    - played while stopped: the notes since it last stopped, or since the last pause of five seconds
      with no note held (each try is a take), placed from the playhead on, spaced as they were played.
    Recording clears it (those notes are in the recording) and so does a capture. */
namespace label::midicapture
{

namespace te = tracktion::engine;

/** One note on or off, or a pedal or wheel that moved, as it was played. */
struct Event
{
    int note = 0;
    int velocity = 0;      // 1..127 for a note on, 0 for a note off
    double wall = 0;       // when it was played, in seconds (see Recorder::now)
    double songTime = 0;   // where the song was then (meaningful only while rolling)
    bool rolling = false;  // the song was playing
    int pass = 0;          // increases each time the song starts or stops
    int controller = -1;   // -1 for a note; else the pedal or wheel (its type as Tracktion has it),
    int value = 0;         // and where it is now (0..16383, as Tracktion keeps it)
};

/** Whether playing this controller is part of a performance: the pedals (sustain, sostenuto, soft),
    the modulation wheel, breath, expression and pitch bend. Other knobs aren't captured. */
bool isPlayed (int controllerType);

/** A captured note, in song seconds. */
struct Note
{
    int pitch = 0;
    double start = 0;
    double length = 0;
    int velocity = 100;
};

/** Played while stopped, this long without a note begins a new take (seconds). */
constexpr double pauseBetweenTakes = 5.0;

/** The notes of the latest take (see above), in the order played. A note still held ends at
    nowWall. Plain function, so tests can drive it without devices. */
std::vector<Note> latestTake (const std::vector<Event>&, double playhead, double nowWall);

/** A pedal or wheel of the take, in song seconds. */
struct Control
{
    int type = 0;
    double time = 0;
    int value = 0;         // 0..16383
};

/** What the pedals and wheels did during that take: where each stood at its first note, and its
    moves up to the last note's end. A pedal still down then comes up when it did, or there. */
std::vector<Control> latestControls (const std::vector<Event>&, double playhead, double nowWall);

/** A take ready to go on a track: in the song's beats. */
struct Phrase
{
    struct Note { int pitch = 0; double start = 0, length = 0; int velocity = 100; };
    struct Control { int type = 0; double beat = 0; int value = 0; };
    std::vector<Note> notes;
    std::vector<Control> controls;
};

/** Puts it on the track, as a recording there would go ("Over a clip" in the MIDI settings): into
    the MIDI clip it was played over (made longer if need be), or with `replace` in place of what was
    there. Over nothing, a muted clip or one that repeats, it's a clip of its own, from the beat it
    starts in to the end of the beat it ends in. Returns the clip it's in. */
te::MidiClip* putOn (te::AudioTrack&, const Phrase&, bool replace, juce::UndoManager&);

/** Listens to the open song's merged MIDI input. Message thread for everything but the input's
    own callback (the MIDI thread, or the message thread for musical typing). */
class Recorder final : private te::InputDeviceInstance::Consumer,
                       private juce::Timer
{
public:
    Recorder();
    ~Recorder() override;

    /** Listens to this song's merged MIDI input (again, if its playback context was rebuilt);
        harmless to call often. */
    void attach (te::Edit&);
    /** Stops listening (before the song closes). */
    void detach();

    /** What's been played so far (oldest first). */
    std::vector<Event> events() const;
    void clear();

    /** A knob, fader, wheel or pedal that moved (daw/MidiControl). */
    struct Controller { int channel = 1, number = 0, value = 0; };
    /** The controllers that moved since the last call, in the order they first did, each where it is now. */
    std::vector<Controller> takeControllers();
    void add (Controller);
    /** Called when one moves, on the MIDI thread (the message thread for the computer's keys). Set
        before attach(). */
    std::function<void()> controllerMoved;

    /** Called by tests: an event as if it came in now. */
    void add (Event);

    /** Now, on the clock the events are written down with (seconds). Tracktion stamps what comes in with
        the audio device's time, which can be far from the computer's: a note still held would end at the
        wrong moment by that much. */
    double now() const;

    /** What a message stamped `stamp` (0: not stamped) says about the two clocks. Called for each message
        by its own thread; returns when it was played, on the events' clock. */
    double heardAt (double stamp);

private:
    void handleIncomingMidiMessage (const juce::MidiMessage&, te::MPESourceID) override;
    void timerCallback() override;

    te::Edit* edit = nullptr;
    te::InputDeviceInstance* instance = nullptr;

    mutable juce::CriticalSection lock;
    std::deque<Event> kept;
    std::vector<Controller> moved;
    int pass = 0;
    bool lastRolling = false;
    std::atomic<double> ahead { 0 }; // the stamps' clock, minus the computer's
};

} // namespace label::midicapture
