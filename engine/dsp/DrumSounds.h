#pragma once

#include "dsp/DrumPlayer.h"

namespace label::drums
{

/** Label's own drum sounds, calculated from sine waves, noise and filters, so Label ships (and
    owes) no recordings. Made once at 48 kHz, the first time each is asked for, and then treated
    like any recording. */
struct Sound
{
    const char* id;     // stable: songs name it
    const char* name;
    int note;           // where the General MIDI drum map puts it
    int choke;          // its choke group in the standard kit (0: none)
};

/** The standard kit, by note (36-51: the sixteen pads). */
const std::vector<Sound>& sounds();

constexpr double soundRate = 48000.0;

/** A sound by id at soundRate; null for an unknown id. Message thread. */
std::shared_ptr<const Sample> makeSound (const juce::String& id);

} // namespace label::drums
