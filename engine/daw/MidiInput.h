#pragma once

#include <tracktion_engine/tracktion_engine.h>

/** Playing and recording from MIDI keyboards (and the computer's own keys).

    Plain terms: Tracktion lists every MIDI input the computer has, plus one it makes itself, "All
    MIDI Ins", which merges them. Label uses only that one: arming an instrument track
    connects all MIDI inputs to it, so whatever keyboard is plugged in plays the track at once, and
    recording writes what's played into a MIDI clip (Tracktion records it; Label names the clip).
    Several armed tracks all play (layering).

    The computer's keys ("musical typing") and the on-screen keyboard press notes on the same
    input, through Tracktion's keyboard state, so they travel exactly the path a hardware keyboard
    does: live play, recording, the plugin helpers.

    Arming is never saved, as for audio tracks (daw/Recording.h). */
namespace label::midiinput
{

namespace te = tracktion::engine;

/** Makes the merged input ready: asks Tracktion for its MIDI device list if it has none yet (it
    comes a moment later), turns the input on and sets it to be heard while armed. Call at start;
    harmless to call again. */
void prepare (te::Engine&);

/** The MIDI keyboards and controllers connected now, by name (not the merged input itself). */
juce::StringArray deviceNames (te::Engine&);

/** Whether a keyboard that's on can't be used, as another program has it: Windows gives a port to one
    program at a time (a browser, another DAW, the keyboard's own editor). */
bool isWaiting (te::InputDevice&);

/** Tries the waiting keyboards again (none waiting: it does nothing) and says what changed since the
    last call. Message thread, now and then. */
class PortWatch
{
public:
    struct News { juce::StringArray taken, ready; };

    News retry (te::Engine&);

    /** What changed, given who waits now (id and name). One turned off or unplugged is no news. */
    News update (const std::map<juce::String, juce::String>& waiting, const juce::StringArray& usable);

private:
    std::map<juce::String, juce::String> known;
};

/** Instrument and vocal tracks take MIDI (a vocal track plays a stand-in tone for live notes,
    vocal/core/LiveTone.h, and records them as notes to sing); audio tracks and buses don't. */
bool takesMidi (te::AudioTrack&);

/** The sources Tracktion stamps on messages from the MIDI inputs (the merged input and each
    keyboard), so a vocal track can tell live notes from its clips' (LiveTone::setLiveSources). */
std::vector<uint32_t> liveSources (te::Engine&);

bool isArmed (te::AudioTrack&);

/** Arms (or disarms) the track for MIDI: it plays what the inputs play while armed, and records
    it. False if the track can't take MIDI or the merged input isn't available. */
bool setArmed (te::AudioTrack&, bool armed);

/** Presses (velocity > 0) or lets go of a note on the merged input: musical typing and the
    on-screen keyboard. Message thread. */
void playNote (te::Engine&, int note, float velocity);

/** The merged input's meter, which sees every note played on any keyboard or with musical typing
    (for the status bar's MIDI light); null until the input exists. */
te::LevelMeasurer* activityMeter (te::Engine&);

/** Lets go of every note the computer's keys hold (focus lost, mode switched off). */
void releaseAll (te::Engine&);

/** A controller change on the merged input, as a keyboard's pedal or knob sends it (musical
    typing's Tab is the sustain pedal, controller 64). Armed and selected tracks play it and
    record it. Message thread. */
void sendController (te::Engine&, int controller, int value);

/** MIDI panic: lets go of every held key and pedal on the merged input, and tells every track's
    instrument to stop every note (a note stuck after a plugin or a keyboard went away). */
void panic (te::Engine&, te::Edit&);

/** Recording over a MIDI clip: "merge" adds what's played to the clip's notes (overdub; Tracktion's
    and Label's default, and on a loop each pass adds to the last), "replace" clears the recorded
    stretch first, "takes" makes a new clip whose passes are takes (loop recording, daw/MidiTakes).
    Set on the merged input; the session keeps the choice in Label's settings and sets it again
    when the input appears or a recording starts. */
void setRecordingMode (te::Engine&, const juce::String& mode);
juce::String recordingMode (te::Engine&);

/** How a MIDI keyboard's keys answer: "played" (as they come, the default), "light" (loud with
    less force), "heavy" (soft for longer) or "fixed" (every note at `fixed`, 1..127). */
struct Touch
{
    juce::String curve { "played" };
    int fixed = 100;
};

/** The touch with an unknown curve as "played" and `fixed` within 1..127. */
Touch checked (Touch);

/** A key's velocity (0..1, above 0 for a note on) with a touch. */
float touched (float velocity, const Touch&);

/** Sets the touch for every connected keyboard: what is heard, recorded and captured. Musical typing
    and the on-screen pads keep the velocity they choose. */
void setTouch (const Touch&);

/** Quantize on input: recorded (and captured) notes snap to a grid as they come in. Label's names
    for the grids, as the settings keep them: "off" (as played, the default), "1/4", "1/8", "1/8t"
    (eighth-note triplets), "1/16", "1/32"; fractions of a quarter note. */
struct Grid
{
    const char* name;      // Label's ("1/16")
    const char* tracktion; // Tracktion's QuantisationType name ("1/4 beat": a quarter of a beat)
    double beats;          // grid step in quarter-note beats (0: off)
};

/** The grid for a name; unknown names are "off". */
Grid gridFor (const juce::String& name);

/** Every grid, in the order the setting lists them. */
const std::vector<Grid>& grids();

/** Sets the grid on the merged input (Tracktion snaps note-ons to the nearest step and note-offs up
    to the next one while recording). */
void setQuantise (te::Engine&, const juce::String& name);

/** A time in beats on the grid (unchanged when the grid is off). */
double snap (double beats, const Grid&);

} // namespace label::midiinput
