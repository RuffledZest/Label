#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace label::native
{

/** Sets WebView2's first-paint background. Must run before the WebView is created,
    otherwise WebView2 paints white until JUCE applies its own background colour. */
void setWebViewStartupBackground (juce::Colour);

/** Colours the OS title bar to match the app (Windows 11; ignored elsewhere).
    Call after the window is on the desktop and before it becomes visible. */
void setTitleBarColours (juce::Component& window, juce::Colour background, juce::Colour text);

} // namespace label::native
