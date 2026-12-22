#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace label::presets
{

namespace te = tracktion::engine;

/** Effect presets (mixing step 2b): an effect's settings saved under a name, in Label's own folder
    (its data folder / Presets / one folder per kind of effect), for built-in effects and VST3/CLAP
    plugins alike. A preset holds the settings only: not the effect's automation, nor whether it's
    bypassed. A third-party plugin's settings are its own data (what the plugin saves in a song),
    so its presets load into the same plugin in the same format.

    Plain terms: "settings" here is a juce::ValueTree of the plugin's properties, the same shape
    Tracktion keeps in the song, minus the parts that belong to this one copy (its id, window
    position, automation curves). */

/** The folder a plugin's presets live in. */
juce::File folderFor (te::Plugin&);

/** The plugin's presets, by name, sorted. */
juce::StringArray list (te::Plugin&);

/** Saves the plugin's current settings under a name. Fails with "exists:<message>" when a preset
    of that name exists and overwrite is false. */
juce::Result save (te::Plugin&, const juce::String& name, bool overwrite);

juce::Result remove (te::Plugin&, const juce::String& name);

/** A saved preset's settings, or an invalid tree if there's none by that name (or it isn't
    this kind of plugin's). A drum kit's own files are copied into the plugin's song. */
juce::ValueTree load (te::Plugin&, const juce::String& name);

/** The plugin's current settings: what a preset (or one side of an A/B compare) holds. Read
    without writing anything into the song (so nothing lands in the undo history): a third-party
    plugin is asked for its data directly. */
juce::ValueTree settingsOf (te::Plugin&);

/** False for a third-party plugin that has no data of its own to save (it reports none). */
bool hasSettings (te::Plugin&, const juce::ValueTree& settings);

/** Puts settings on the plugin. Outside the undo history: the caller's undo action calls this
    both ways (a third-party plugin doesn't reload when its saved data changes, so undo must put
    the data back into the plugin itself). Anything a built-in's settings don't mention goes back
    to its default (parameters and plain settings alike, such as a synth's wave shape). An
    automated parameter keeps following its curve. */
void apply (te::Plugin&, const juce::ValueTree& settings);

} // namespace label::presets
