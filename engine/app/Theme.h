#pragma once

#include <juce_graphics/juce_graphics.h>

/** Native-side copies of the UI colours the OS paints before the web UI is ready.
    Keep in sync with the tokens in ui/src/styles.css. */
namespace label::theme
{
    inline const juce::Colour surface0 { 0xff0c0c0e }; // --surface-0: window/page background
    inline const juce::Colour surface1 { 0xff141417 }; // --surface-1: header, so the title bar blends in
    inline const juce::Colour text     { 0xffececef }; // --text
}
