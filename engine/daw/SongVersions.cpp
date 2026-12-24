#include "daw/SongVersions.h"

#include <algorithm>

#include "daw/Log.h"

namespace label::songversions
{

namespace
{
    // In UTC, so a change of the clocks can't put them out of order: 20261224T024512.123Z.json
    juce::String nameFor (juce::Time time)
    {
        const auto utc = time - juce::RelativeTime::milliseconds (time.getUTCOffsetSeconds() * (juce::int64) 1000);
        return utc.formatted ("%Y%m%dT%H%M%S") + "." + juce::String (utc.getMilliseconds()).paddedLeft ('0', 3) + "Z";
    }

    juce::Time timeOf (const juce::String& name)    { return juce::Time::fromISO8601 (name); }
}

juce::File folderIn (const juce::File& bundle)      { return bundle.getChildFile ("versions"); }

std::vector<Version> list (const juce::File& bundle)
{
    std::vector<Version> all;
    for (const auto& file : folderIn (bundle).findChildFiles (juce::File::findFiles, false, "*.json"))
        if (const auto time = timeOf (file.getFileNameWithoutExtension()); time.toMilliseconds() > 0)
            all.push_back ({ file.getFileName(), time });

    std::sort (all.begin(), all.end(), [] (const Version& a, const Version& b) { return a.savedAt > b.savedAt; });
    return all;
}

std::vector<bool> worthKeeping (const std::vector<juce::Time>& savedAt)
{
    std::vector<bool> keep (savedAt.size(), false);
    size_t kept = 0;
    juce::Time last;

    for (size_t i = 0; i < savedAt.size() && kept < 60; ++i)
    {
        const auto age = savedAt.front() - savedAt[i];
        const auto apart = age < juce::RelativeTime::days (1) ? juce::RelativeTime::minutes (10) : juce::RelativeTime::days (1);
        if (i < 5 || last - savedAt[i] >= apart)
        {
            keep[i] = true;
            last = savedAt[i];
            ++kept;
        }
    }

    return keep;
}

void keepCurrent (const juce::File& bundle, const juce::File& next)
{
    const auto current = bundle.getChildFile ("project.json");
    if (! current.existsAsFile() || current.hasIdenticalContentTo (next))
        return;

    const auto folder = folderIn (bundle);
    // Some disks, and JUCE on Linux, know only the second a file was written in: the next saved in
    // the same one goes just after it.
    auto written = current.getLastModificationTime();
    auto target = folder.getChildFile (nameFor (written) + ".json");
    while (target.existsAsFile() && ! target.hasIdenticalContentTo (current))
    {
        written += juce::RelativeTime::milliseconds (1);
        target = folder.getChildFile (nameFor (written) + ".json");
    }

    if (! folder.createDirectory() || (! target.existsAsFile() && ! current.copyFileTo (target)))
    {
        logLine ("couldn't keep the version before this save in " + folder.getFullPathName());
        return;
    }

    const auto all = list (bundle);
    std::vector<juce::Time> times;
    for (const auto& v : all)
        times.push_back (v.savedAt);
    const auto keep = worthKeeping (times);
    for (size_t i = 0; i < all.size(); ++i)
        if (! keep[i])
            folder.getChildFile (all[i].id).deleteFile();
}

juce::Result read (const juce::File& bundle, const juce::String& id, juce::var& project)
{
    const auto all = list (bundle);
    if (std::none_of (all.begin(), all.end(), [&] (const Version& v) { return v.id == id; })) // and so never a path
        return juce::Result::fail ("That version is no longer there.");
    if (const auto parsed = juce::JSON::parse (folderIn (bundle).getChildFile (id).loadFileAsString(), project); parsed.failed())
        return juce::Result::fail ("That version is damaged: " + parsed.getErrorMessage());
    return juce::Result::ok();
}

} // namespace label::songversions
