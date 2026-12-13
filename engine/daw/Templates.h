#pragma once

#include <juce_core/juce_core.h>
#include <functional>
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

} // namespace label::templates
