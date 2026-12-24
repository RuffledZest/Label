#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <vector>

/** Song markers (arranging step 3): named, coloured points along the song ("Verse", "Chorus").

    A marker sits at a beat, so tempo changes keep it on its bar, as they keep clips. Moving a
    time-signature change moves bar lines, not beats: a marker keeps its beat then too.

    Plain terms: the list is stored on the edit's own state (one property holding a small JSON
    list), like the end marker and the loop range, so every change is undoable, marks the song
    as changed and is saved with it. Each edit replaces the whole list, which keeps an undo step
    simple: it puts back the list as it was. Songs have a handful of markers, so this is cheap. */
namespace label::markers
{

namespace te = tracktion::engine;

struct Marker
{
    juce::String id;
    double beat = 0;
    juce::String name;
    juce::String colour;
    bool operator== (const Marker&) const = default;
};

/** Names are cut to this many characters. */
constexpr int maxNameLength = 40;
/** A song can have this many markers. */
constexpr int maxMarkers = 256;
/** Two markers can't be closer than this (beats). */
constexpr double minGapBeats = 1.0 / 64.0;

/** The colours a marker can have (the UI draws each one; "" is the default). */
const juce::StringArray& colours();
/** A colour's own shade, as the UI draws it (arrange.css), and the colour nearest to a shade (""
    for a grey): for files that write colours as numbers. */
juce::Colour shadeOf (const juce::String& colour);
juce::String nearestTo (juce::Colour);

/** The song's markers, sorted by beat. */
std::vector<Marker> listOf (const te::Edit&);

/** For the UI: [{ "id", "beat", "time" (seconds), "name", "colour" }, ...], sorted by beat. */
juce::var describe (const te::Edit&);

/** Replaces the whole list (opening a song: no undo manager; a section edit: the edit's). Invalid
    entries are dropped, names trimmed and cut, unknown colours made the default, missing or
    repeated ids replaced. */
void setAll (te::Edit&, std::vector<Marker>, juce::UndoManager* = nullptr);

/** Edits, each one undo step on the edit's undo manager (the caller names it). An empty string,
    or why it was refused (nothing changed then). add() gives the new marker's id in `madeId`.
    A missing name becomes "Marker N" (the lowest N not taken). */
juce::String add (te::Edit&, double beat, juce::String name, juce::String colour, juce::String* madeId = nullptr);
juce::String rename (te::Edit&, const juce::String& id, juce::String name);
juce::String recolour (te::Edit&, const juce::String& id, const juce::String& colour);
juce::String move (te::Edit&, const juce::String& id, double beat);
juce::String remove (te::Edit&, const juce::String& id);

/** A marker's time in seconds now. */
double timeOf (const te::Edit&, const Marker&);

} // namespace label::markers
