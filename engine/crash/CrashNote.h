#pragma once

#include <juce_core/juce_core.h>

/*  When Label or one of its helpers crashes, a note saying where: Crashes\<time>.txt in Label's data
    folder, which Help → Report a Problem… adds to a report. Nothing sends it anywhere.

    On Windows each step is a program and how far into it: "2: Label.exe + 0x1a2b3c". That is all an
    installed Label can say, as it ships without its symbols; tools/package/crash-lookup.mjs turns it
    into function names with the .map files the installer script keeps for each release. The note
    is written first without allocating anything (a crash can leave the heap broken), then again
    with the names this computer knows. */
namespace label::crashnote
{

/** Label's data folder's Crashes, or the folder LABEL_CRASH_FOLDER names (the unit tests crash
    helpers on purpose: not into the user's). `appFolder`: daw/AppFolders.h's name for it. */
juce::File folder (const juce::String& appFolder);

/** Writes a note whenever this program crashes, from now on. `program`: how the note names it
    ("Label"); `prefix`: what its notes' file names begin with. */
void install (const juce::File& folder, const juce::String& program, const juce::String& prefix = {});

/** Writes one now, for an end that isn't a crash to the system (the debug runtime's checks). */
void write (const char* reason);

} // namespace label::crashnote
