#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label::effects
{

namespace te = tracktion::engine;

/** A built-in effect the user can insert on a track or the master. */
struct EffectType
{
    const char* id;     // Label's id, used by the UI ("eq", "limiter", ...)
    const char* name;   // shown in menus and on the insert slot
    bool midi = false;  // changes an instrument's notes, before it (isMidi)
};

const std::vector<EffectType>& list();

/** Registers Label's own plugin types (the Limiter, and the VocalPlugin of Vocal tracks)
    with the engine. Call once at startup. */
void registerBuiltIns (te::Engine&);

/** Creates a built-in effect (nullptr for an unknown id). */
te::Plugin::Ptr create (te::Edit&, const juce::String& id);

/** A plugin and its parameters for the UI:
    { id, type, name, enabled, params: [{ id, name, value, min, max, text }] }.
    Works for any plugin, built-in or VST3, so the UI needs no per-effect code. */
juce::var describe (te::Plugin&);

/** An effect on notes, not sound (the arpeggiator): it stays before its track's instrument, and
    only an instrument track can have one. */
bool isMidi (te::Plugin&);

/** Ends the notes a track's instruments hold and what its MIDI effects have in hand: after one was
    added, removed or bypassed, the ends of its notes may never come. */
void letGoOfNotes (te::AudioTrack&);

/** The name the user sees (describe's "name", without describing everything else). */
juce::String nameOf (te::Plugin&);

/** How far each compressor, limiter, gate and de-esser turned the sound down since the last call:
    { plugin id: dB }, without those that did nothing (void when none did). */
juce::var reductions (te::Edit&);

/** Sets a parameter by its id; false if the plugin has no such parameter. */
bool setParameter (te::Plugin&, const juce::String& paramId, float value);

} // namespace label::effects
