#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <vector>

/** The song's tempo map: a tempo from the start, then any number of changes along the song
    (Vocal Pro step 6).

    Plain terms: Tracktion keeps tempos as settings at beat positions (its TempoSequence) and
    already plays, records, exports and places MIDI and vocal notes through them. This module is
    Label's way to read and edit them, shared by the song file, the commands and the state sent
    to the UI. A change is a jump to a new tempo (Tracktion's curve 1); one that ramps glides
    in a straight line to the next change's tempo instead (curve 0). Tracktion plays a ramp as
    short steps of one tempo each (four a beat, at most a hundred), and stepsOf gives those very
    steps, so whoever does sums on the map (the UI, a MIDI file) agrees with what is played.
    Beats are Tracktion's (quarter notes at the song's time signature; see the UI's time maths).

    Editing keeps the song in time with its bars: clips and automation after a change keep
    their beat positions (Tracktion remaps them), and so do the loop range and a placed end marker. */
namespace label::tempo
{

namespace te = tracktion::engine;

struct Change
{
    double beat = 0;
    double bpm = 120;
    bool ramp = false;  // glides to the next change's tempo (never set on the last)
    bool operator== (const Change&) const = default;
};

constexpr double minBpm = 20.0, maxBpm = 999.0;

/** Changes closer than this (in beats) to each other or to the start are refused. */
constexpr double minGapBeats = 1.0 / 16.0;

/** The tempo map, first at beat 0. */
std::vector<Change> changesOf (const te::Edit&);

/** The tempo at a beat of a list of changes, along its ramps. */
double bpmAt (const std::vector<Change>&, double beat);

/** One tempo from a beat (at `time` seconds) to the next step. */
struct Step
{
    double beat = 0, bpm = 120, time = 0;
};

/** The map as it is played: the changes, with each ramp as its steps. */
std::vector<Step> stepsOf (const te::Edit&);

/** For the UI: [{ "beat", "bpm", "time" (seconds) }, ...], first at beat 0. One that ramps also
    has "ramp": true and "steps", the rest of its steps ([{ "beat", "bpm", "time" }, ...]). */
juce::var describe (const te::Edit&);

/** Replaces the whole map (opening a song): the first change's tempo from beat 0, the others
    where they are, sorted; invalid or too-close ones dropped. Nothing is remapped (the song's
    clips are placed after, in their saved seconds). */
void setChanges (te::Edit&, std::vector<Change>);

/** Edits, each one undo step on the edit's undo manager (the caller names it). An empty
    string, or why it was refused. Index 0 is the song's starting tempo: it can't move or go. */
juce::String setBpm (te::Edit&, int index, double bpm);
juce::String add (te::Edit&, double beat, double bpm);
juce::String move (te::Edit&, int index, double beat);
juce::String remove (te::Edit&, int index);
/** Makes a change glide to the next one's tempo, or hold its own until it. */
juce::String setRamp (te::Edit&, int index, bool ramp);

//==============================================================================
/** Time-signature changes along the song (arranging step 2).

    A change sits on a bar line and sets how many beats its bars have (the top number). The
    beat itself (the bottom number) is the song's own and the same everywhere: a beat is the
    time signature's denominator note, and notes, clips and automation are kept in beats, so a
    different beat mid-song would play every later note at a different length. Changing the
    bottom number changes it for the whole song (setMeter on index 0).

    Because the beat never changes, adding, moving or removing a change moves nothing in time:
    only the bar lines (and bar numbers) after it change. */
struct Meter
{
    double beat = 0;
    int numerator = 4;
    bool operator== (const Meter&) const = default;
};

constexpr int maxNumerator = 16;

/** True for the denominators Label offers (2, 4, 8, 16). */
bool isDenominator (int);

/** The song's meters, first at beat 0. */
std::vector<Meter> metersOf (const te::Edit&);
/** The song's bottom number (beat note). */
int denominatorOf (const te::Edit&);

/** For the UI: [{ "beat", "numerator", "denominator", "time" (seconds), "bar" (1-based) }, ...],
    first at beat 0. */
juce::var describeMeters (const te::Edit&);

/** The beat where bar `bar` (1-based) starts, on the song's meters. */
double beatOfBar (const te::Edit&, int bar);
/** The bar (1-based) a beat is in. */
int barAt (const te::Edit&, double beat);

/** Replaces all meters (opening a song): the first from beat 0, the others at their beats,
    sorted; any that isn't on a bar line of the ones before it, or isn't valid, is dropped. */
void setMeters (te::Edit&, std::vector<Meter>, int denominator);

/** Edits, each one undo step on the edit's undo manager (the caller names it). An empty
    string, or why it was refused. Index 0 is the song's own time signature: it stays at the
    start; setting it can change the bottom number (for the whole song). */
juce::String setMeter (te::Edit&, int index, int numerator, int denominator);
juce::String addMeter (te::Edit&, int bar, int numerator);
juce::String moveMeter (te::Edit&, int index, int bar);
juce::String removeMeter (te::Edit&, int index);

} // namespace label::tempo
