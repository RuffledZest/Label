#pragma once

#include <juce_core/juce_core.h>

namespace label
{

/** One line in Label's log, stamped with the time of day: "<name> 19:35:11: <text>".
    juce::Logger prints to the terminal (stderr) on Linux and macOS in every build, so a tester's
    log shows these even from a release build (DBG doesn't). On Windows it reaches a debugger only. */
inline void logLine (const juce::String& text)
{
    juce::Logger::writeToLog (LABEL_PRODUCT_NAME " " + juce::Time::getCurrentTime().toString (false, true, true, true) + ": " + text);
}

} // namespace label
