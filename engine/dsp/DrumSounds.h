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

/** A whole kit: the same sixteen drums on the same notes, so a beat can change kits. */
struct KitInfo
{
    const char* id;     // stable: songs name it; "" is the standard kit
    const char* name;
};

const std::vector<KitInfo>& kits();

/** The id makeSound() takes for a note of a kit (the standard kit's for a kit this version doesn't
    know); empty if no drum is on that note. */
juce::String soundOn (const juce::String& kit, int note);

constexpr double soundRate = 48000.0;

/** A sound by id ("snare", or "boom/snare" for a kit's own) at soundRate; null for an unknown id. Message thread. */
std::shared_ptr<const Sample> makeSound (const juce::String& id);

} // namespace label::drums
