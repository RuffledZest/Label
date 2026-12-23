#pragma once

#include <optional>
#include <tracktion_engine/tracktion_engine.h>
#include <vector>

/** MIDI control: a knob, fader or wheel of a keyboard moves a parameter (a fader, a pan, a send, an
    effect's or instrument's setting).

    Plain terms: the song keeps a list of links, each from a parameter (named by its automation key,
    daw/Automation.h) to a controller number on a channel. The session hears the controllers with
    the MIDI it captures (midicapture::Recorder) and moves what they are linked to. A parameter has
    one controller at most; a controller can move several parameters. */
namespace label::midicontrol
{

namespace te = tracktion::engine;

struct Link
{
    juce::String key;
    int channel = 1;     // 1 to 16
    int controller = 0;  // 0 to 119 (the ones above are commands, such as "all notes off")
};

bool isUsable (int channel, int controller);

/** The song's links whose parameter is still in it (one that was deleted comes back with undo). */
std::vector<Link> linksOf (te::Edit&);

/** Links a parameter to a controller, instead of the one it had; or to none. */
void link (te::Edit&, const juce::String& key, std::optional<std::pair<int, int>> channelAndController, juce::UndoManager*);

/** The value a controller at 0 to 127 gives a parameter: all of its range, 64 being the middle
    exactly (a pan's centre). */
float valueFor (te::AutomatableParameter&, int controllerValue);

/** For the window: [{ key, channel, controller }]. */
juce::var describe (te::Edit&);

} // namespace label::midicontrol
