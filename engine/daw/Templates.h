#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <tracktion_engine/tracktion_engine.h>
#include <vector>

/** Song templates (arranging step 7b): File → New from Template, and the empty song's chips.

    Built-in ones are made in code, from the tracks they list (Label has no files to ship). The
    user's own are .label bundles in Label's local app-data Templates folder, written by Save as
    Template (Project::saveAsTemplate) and opened as a new untitled copy
    (Project::createFromTemplate). Ids: a built-in's own ("song"), "user:" + the bundle's name. */
namespace label::templates
{

struct TrackSpec
{
    const char* kind;   // as track.add takes it: "vocal" or "instrument"
    const char* preset; // an instrument preset id, or ""
};

struct BuiltIn
{
    const char* id;
    const char* name;
    const char* description;
    std::vector<TrackSpec> tracks;
};

const std::vector<BuiltIn>& builtIns();
const BuiltIn* findBuiltIn (const juce::String& id);

/** Where the user's templates are kept. */
juce::File folder();

/** The user's templates, by name (sorted), as bundles. */
juce::Array<juce::File> userTemplates();

/** The bundle a user template's id names, or an empty File for any other id. */
juce::File bundleFor (const juce::String& id);

/** A name made safe as a file name (empty if nothing usable is left). */
juce::String cleanName (const juce::String&);

/** Writes a template bundle with `write` into a staging folder next to `target` (".saving", which
    userTemplates doesn't list), then swaps it in for `target`, which may exist. A failed write or
    swap leaves the old template as it was: replacing a template never loses both. */
juce::Result replaceBundle (const juce::File& target, const std::function<juce::Result (const juce::File&)>& write);

//==============================================================================
/** Track templates: one track's setup (its kind, instrument and effects with their settings,
    volume, pan, name and colour), without its clips, automation, sends or inputs. Kept as XML in
    the Templates/Tracks folder; + Track adds a copy with new ids (as Tracktion pastes tracks). */
juce::File trackFolder();

/** The user's track templates' names, sorted. */
juce::StringArray trackTemplates();

/** Saves `track` as track template `name`. Fails if the name is taken and overwrite is false
    (the message then starts "exists:"). */
juce::Result saveTrack (tracktion::engine::AudioTrack&, const juce::String& name, bool overwrite);

/** Adds a copy of track template `name` at the end of the song; nullptr (and why) if it can't. */
tracktion::engine::AudioTrack* addTrack (tracktion::engine::Edit&, const juce::String& name, juce::String& error);

bool deleteTrack (const juce::String& name);

} // namespace label::templates
