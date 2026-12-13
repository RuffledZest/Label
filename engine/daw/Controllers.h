#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <optional>

/** Controller lanes on MIDI clips (arranging step 6b): MIDI CCs (mod wheel, expression,
    sustain, any of 0-127) and pitch bend, drawn under the piano roll.

    Plain terms: Tracktion keeps a MIDI clip's controller events next to its notes (each one a
    beat, a controller type and a value) and plays them with the notes. Label names each lane
    by a short key, "cc1", "cc64" or "pitchBend", and shows values in MIDI's own units: 0-127 for
    a CC, -8192..8191 for pitch bend (0 = centre). In the song and in project.json a clip lists
    its lanes as { "cc1": [beat, value, beat, value, ...], ... }, beats from the clip's content
    start like its notes. A value holds until the lane's next event (MIDI sends steps, not
    curves). Each edit replaces one lane, so it is one undo step. */
namespace label::controllers
{

namespace te = tracktion::engine;

/** A lane can hold this many events. */
constexpr int maxEvents = 16384;

/** Tracktion's controller type for a lane key ("cc0".."cc127", "pitchBend"); nothing for any
    other key. */
std::optional<int> typeOf (const juce::String& lane);

/** The lane key for a Tracktion controller type; empty for types Label has no lane for
    (program changes, aftertouch, ...: kept, but not shown). */
juce::String laneOf (int type);

/** An event's value in MIDI units (CC 0..127, pitch bend -8192..8191). */
int valueOf (const te::MidiControllerEvent&);

/** The clip's lanes as { lane: [beat, value, ...] }, events in beat order. Void when it has none.
    A clip with takes: the playing take's (each take has its own lanes; the MidiList version
    reads any one). */
juce::var toJson (const te::MidiClip&);
juce::var toJson (const te::MidiList&);

/** Why `flat` can't be one lane's points (an error message), or empty when it can. setLane
    checks this first and changes nothing when it fails. */
juce::String check (const juce::String& lane, const juce::var& flat);

/** Replaces one lane's events with `flat` ([beat, value, ...]). Values are clamped to the lane's
    range, beats below 0 are dropped, events at the same beat keep the last. Returns an error
    message, or empty when it worked. */
juce::String setLane (te::MidiClip&, const juce::String& lane, const juce::var& flat, juce::UndoManager*);
juce::String setLane (te::MidiList&, const juce::String& lane, const juce::var& flat, juce::UndoManager*);

/** Sets every lane in `lanes` (as toJson gives), leaving lanes it doesn't name alone. Unknown
    keys are skipped. For opening songs and imports. */
void setLanes (te::MidiClip&, const juce::var& lanes, juce::UndoManager*);
void setLanes (te::MidiList&, const juce::var& lanes, juce::UndoManager*);

} // namespace label::controllers
