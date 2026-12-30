#pragma once

#include <juce_core/juce_core.h>
#include <functional>

/** Setting a control to what it should READ, "-12 dB" or "1.2 kHz" or "Low Pass", whatever its own
    scale is. A third-party plugin's parameters all run from 0 to 1 and only the plugin knows what a
    value means, so this asks it for the text of several values and closes in on the wanted one. */
namespace label::valuesearch
{

/** A shown value: its number, and the unit after it in lower case. Hz and kHz, and s and ms, count as
    one unit: `scaled` is in Hz or seconds. */
struct Reading
{
    double number = 0, scaled = 0;
    juce::String unit;
};

/** False for a name without a number ("Low Pass"). */
bool read (const juce::String& shown, Reading&);

struct Found
{
    bool ok = false;
    float value = 0;    // 0 to 1
    juce::String shown; // what the control reads there: the nearest it can get
    juce::String error; // for the user or the assistant, with what it can read instead
};

/** textOf: the text for a value from 0 to 1. steps: how many values the control has (0 or a big number
    for a smooth one). shouldStop: gives up, as a plugin that hangs would hold Label up. */
Found find (const std::function<juce::String (float)>& textOf, const juce::String& wanted, int steps,
            const std::function<bool()>& shouldStop);

} // namespace label::valuesearch
