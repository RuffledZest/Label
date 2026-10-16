#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <optional>

namespace label
{

/** Serves the built React UI (embedded in the executable as a zip) to the
    WebView, so release builds need no web server and no loose files. */
class EmbeddedUI final
{
public:
    EmbeddedUI();
    ~EmbeddedUI();

    std::optional<juce::WebBrowserComponent::Resource> get (const juce::String& url);

private:
    std::unique_ptr<juce::ZipFile> zip;
};

} // namespace label
