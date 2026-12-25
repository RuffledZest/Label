#pragma once

#include "app/Theme.h"
#include <juce_gui_extra/juce_gui_extra.h>

namespace label
{

/** A web view that is dark underneath. JUCE paints white where the page will go, and that layer shows
    whenever the page isn't there, such as while Windows fades a closing window out.
    (tests/e2e/close-flash-test.mjs films it.) */
struct DarkWebView final : juce::WebBrowserComponent
{
    using WebBrowserComponent::WebBrowserComponent;

    void paint (juce::Graphics& g) override
    {
        WebBrowserComponent::paint (g); // also makes the browser if it isn't there yet
        g.fillAll (theme::surface0);
    }
};

} // namespace label
