#pragma once

#include <juce_core/juce_core.h>

namespace label::problemreport
{
/*  What Help → Report a Problem… adds to a report: the computer and its sound, and where Label or a
    helper last crashed (program names and places in them, a plugin's among them). Nothing about the
    song, no folders; the window shows all of it
    first, and it goes to GitHub only when the user continues there. */

/** "Label 0.9.0 · Windows 11 (64-bit)", the processor and memory, and the audio device, a line each.
    `audio`: DawEngine::describeOutputDevice. */
inline juce::String system (const juce::var& audio)
{
    juce::StringArray lines;
    lines.add (LABEL_PRODUCT_NAME " " LABEL_PRODUCT_VERSION ", " + juce::SystemStats::getOperatingSystemName()
               + (juce::SystemStats::isOperatingSystem64Bit() ? " (64-bit)" : ""));
    lines.add (juce::SystemStats::getCpuModel().trim() + ", " + juce::String (juce::SystemStats::getNumCpus()) + " threads, "
               + juce::String (juce::roundToInt (juce::SystemStats::getMemorySizeInMegabytes() / 1024.0)) + " GB");
    lines.add (audio.isObject() ? "Audio: " + audio["driver"].toString() + ", " + audio["device"].toString() + ", "
                                      + juce::String (juce::roundToInt ((double) audio["sampleRate"])) + " Hz, " + audio["bufferSize"].toString() + " samples"
                                : juce::String ("Audio: no device open"));
    return lines.joinIntoString ("\n");
}

struct Crash
{
    juce::Time time;
    juce::String text; // the version, then where it was, innermost first
};

/** The last crash note (crash/CrashNote writes them: Label's and its helpers') from the fortnight before `now`, without the lines
    every note begins with; an empty text when there is none. */
inline Crash lastCrash (const juce::File& folder, juce::Time now, int maxLines = 14)
{
    juce::File newest;
    for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*.txt"))
        if (newest == juce::File() || file.getLastModificationTime() > newest.getLastModificationTime())
            newest = file;

    const auto time = newest.getLastModificationTime();
    if (newest == juce::File() || time < now - juce::RelativeTime::days (14))
        return {};

    juce::StringArray lines, where;
    lines.addLines (newest.loadFileAsString());
    int from = 1;
    for (int i = 0; i < lines.size(); ++i)
        if (lines[i].contains ("KiUserExceptionDispatcher"))
            from = i + 1; // before it is Windows handing the crash to the note's writer
    for (int i = from; i < lines.size() && where.size() < maxLines; ++i)
        if (const auto line = lines[i].fromFirstOccurrenceOf (": ", false, false).trim(); line.isNotEmpty())
            where.add (line.substring (0, 110));

    return { time, where.isEmpty() ? juce::String() : lines[0] + "\n" + where.joinIntoString ("\n") };
}

} // namespace label::problemreport
