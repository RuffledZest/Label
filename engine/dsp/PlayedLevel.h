#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label
{

namespace te = tracktion::engine;

/** How loud a part asks its instrument to be: MIDI's Volume (CC 7) and Expression (CC 11), which
    MIDI files fade parts with and keyboards send from a slider or pedal. Label's own instruments
    put their sound through one of these; plugins do this themselves.

    Both follow General MIDI's curve (half the value is 12 dB less). Expression is full at 127.
    Volume's usual value is 100, so that leaves the sound as it is and 127 adds 4 dB.

    After playback jumps or stops, the next note starts from the usual values unless the part has
    said otherwise by then: a song that ended faded out isn't silent when played again. Until that
    note, the level stays, so what still rings doesn't swell up.

    Audio-thread rules: apply() never allocates, locks or does I/O. prepare() runs while no audio does.
*/
class PlayedLevel
{
public:
    enum class Hears { both, volume }; // volume: the instrument plays expression its own way

    void prepare (double sampleRate, const te::Edit&, Hears);

    /** Turns the instrument's sound in the block up or down as its messages say. */
    void apply (const te::PluginRenderContext&) noexcept;

    /** Songs from before instruments heard these, with such lanes in them, play as they did
        (format 20). Set as a song opens, before it plays. */
    static void setIgnored (te::Edit&, bool);
    static bool isIgnored (const te::Edit&);

private:
    void hear (const juce::MidiMessage&) noexcept;
    float target() const noexcept;

    juce::SmoothedValue<float> gain { 1.0f };
    double rate = 44100.0;
    int volume = 100, expression = 127;
    bool volumeStale = false, expressionStale = false, snap = false;
    bool on = true, hearsExpression = true;
};

/** Tracktion's synth, saved as it always was, hearing Volume and Expression. */
class SynthInstrument final : public te::FourOscPlugin
{
public:
    using te::FourOscPlugin::FourOscPlugin;
    void initialise (const te::PluginInitialisationInfo&) override;
    void applyToBuffer (const te::PluginRenderContext&) override;

private:
    PlayedLevel played;
};

} // namespace label
