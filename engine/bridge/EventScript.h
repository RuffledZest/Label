#pragma once

#include <juce_core/juce_core.h>

#include <string>

namespace label::bridge
{

/** The script that hands the page an event whose payload is already JSON text, as
    juce::WebBrowserComponent::emitEventIfBrowserIsVisible would for the same payload as a var.

    JUCE's own (WebBrowserComponent::Impl::emitEvent) serialises the var, then escapes the text
    with String::replace, which copies the whole text once for every backslash or quote it
    replaces. A song's state is ~2 MB at 200 tracks and its Windows paths carry many backslashes,
    so that alone took a large part of each refresh; with the text sent as one string (a quote
    escaped per JSON quote) it hung Label for minutes. This escapes in one pass, so the text the
    Session already made is sent as it is.

    The page's side is JUCE's: emitByBackend (eventId, text) parses the text, so listeners get
    the same object either way. The escape is the same as JUCE's: each backslash doubled and
    each ' preceded by one, inside a '...' JavaScript string. JSON text has no raw line breaks or
    other control characters (they are written as \n, \u0001, ...), so nothing else needs one. */
inline juce::String eventScript (const juce::String& eventId, const juce::String& json)
{
    const auto* text = json.toRawUTF8();
    const auto length = json.getNumBytesAsUTF8();

    // The text, plus a byte per backslash or quote, plus the call around it.
    std::string script;
    script.reserve (length + length / 8 + 128);
    script += "window.__JUCE__.backend.emitByBackend(";
    script += eventId.quoted().toStdString();
    script += ", '";

    for (size_t i = 0; i < length; ++i)
    {
        const auto c = text[i];
        if (c == '\\' || c == '\'')
            script += '\\';
        script += c;
    }

    script += "');";
    return juce::String::fromUTF8 (script.data(), (int) script.size());
}

} // namespace label::bridge
