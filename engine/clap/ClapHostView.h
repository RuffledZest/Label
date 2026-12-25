#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#if JUCE_MAC
namespace label::clap
{

/** Puts an empty native view (NSView) into the component, for a CLAP plugin to add its own view to.
    JUCE moves it along when it replaces the window around the component. */
void createHostView (juce::NSViewComponent&);

} // namespace label::clap
#endif
