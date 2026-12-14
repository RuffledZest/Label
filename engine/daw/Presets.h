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
    this kind of plugin's). */
juce::ValueTree load (te::Plugin&, const juce::String& name);

/** The plugin's current settings: what a preset (or one side of an A/B compare) holds. A
    third-party plugin writes them into its state first. */
juce::ValueTree settingsOf (te::Plugin&);

/** Puts settings on the plugin. Outside the undo history: the caller's undo action calls this
    both ways (a third-party plugin doesn't reload when its saved data changes, so undo must put
    the data back into the plugin itself). Parameters a preset doesn't mention go to their
    defaults. */
void apply (te::Plugin&, const juce::ValueTree& settings);

} // namespace label::presets
