#pragma once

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
    - played while stopped: the notes since it last stopped, placed from the playhead on, spaced as
      they were played.
    Recording clears it (those notes are in the recording) and so does a capture. */
namespace label::midicapture
{

namespace te = tracktion::engine;

/** One note on or off as it was played. */
struct Event
{
    int note = 0;
    int velocity = 0;      // 1..127 for a note on, 0 for a note off
    double wall = 0;       // seconds on the computer's clock (when it was played)
    double songTime = 0;   // where the song was then (meaningful only while rolling)
    bool rolling = false;  // the song was playing
    int pass = 0;          // increases each time the song starts or stops
};

/** A captured note, in song seconds. */
struct Note
{
    int pitch = 0;
    double start = 0;
    double length = 0;
    int velocity = 100;
};

/** The notes of the latest take (see above), in the order played. A note still held ends at
    nowWall. Plain function, so tests can drive it without devices. */
std::vector<Note> latestTake (const std::vector<Event>&, double playhead, double nowWall);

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

    /** The computer's clock as events use it (seconds). */
    static double now();

private:
    void handleIncomingMidiMessage (const juce::MidiMessage&, te::MPESourceID) override;
    void timerCallback() override;

    te::Edit* edit = nullptr;
    te::InputDeviceInstance* instance = nullptr;

    mutable juce::CriticalSection lock;
    std::vector<Event> kept;
    std::vector<Controller> moved;
    int pass = 0;
    bool lastRolling = false;
};

} // namespace label::midicapture
