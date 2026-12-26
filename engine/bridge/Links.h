#pragma once

#include <juce_core/juce_core.h>

namespace label::links
{

/** True for a page of the project's own site (About's links: the project, privacy, licences), and
    nothing else: the page can't open arbitrary addresses through Label, whatever asks it to. */
inline bool isProjectPage (const juce::String& url, const juce::String& repository)
{
    if (! repository.startsWith ("https://") || repository.containsAnyOf (" \t\r\n\"'<>"))
        return false;

    if (url.containsAnyOf (" \t\r\n\"'<>\\"))
        return false;

    return url == repository || url.startsWith (repository + "/") || url.startsWith (repository + "#");
}

/** True for the project's Discord invite, exactly as product.json has it. */
inline bool isCommunityPage (const juce::String& url, const juce::String& community)
{
    return community.startsWith ("https://") && ! community.containsAnyOf (" \t\r\n\"'<>\\") && url == community;
}

} // namespace label::links
