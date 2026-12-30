#pragma once

#include "ai/Harness.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

/** The AI assistant's tools (docs/plan-ai.md, step 1): what an AI may do in Label, as a catalogue
    of named tools with descriptions and JSON Schema arguments (what providers and MCP clients read),
    and a runner that turns each call into the same commands Label's UI sends to Session.

    Times are in beats for the AI (musicians count bars and beats; the runner converts with the
    song's tempo), and the AI never gets anything but these tools: no files, no settings, no plugins
    scanning, nothing outside the song.

    In plain C++ terms: the catalogue is a function returning a static list (built once), and the
    runner holds a reference to a small interface (Commands) so tests can give it a fake Session. */
namespace label::ai
{

struct Tool
{
    juce::String name;          // snake_case, as providers expect
    juce::String description;   // what it does, for the AI
    juce::var input;            // JSON Schema of its arguments (an "object" schema)
};

/** Every tool, in a stable order. */
const std::vector<Tool>& tools();

/** How to use the tools well (the chat agent's system prompt, MCP's server instructions). */
juce::String guidance();

/** The catalogue as JSON: [{ name, description, input_schema }]. */
juce::var describeTools();

/** What the runner needs from Label: its command handler. Session in the app, a fake in tests. */
struct Commands
{
    virtual ~Commands() = default;

    /** Runs one command, shaped as the UI sends it ({ type, ... }), and returns its reply
        ({ ok: true, ... } or { ok: false, error }). */
    virtual juce::var send (const juce::var& command) = 0;

    /** The same for a command that takes a while (a render): `reply` gets its answer when it has one,
        on the message thread, maybe long after this returns, or never if Label closes first. */
    virtual void sendSlow (const juce::var& command, std::function<void (juce::var)> reply)    { reply (send (command)); }
};

class ToolRunner
{
public:
    explicit ToolRunner (Commands&);

    /** Asked before the AI deletes a track or clip it didn't make in this turn: true lets it.
        Unset, such a delete is refused with { needsConfirmation: true }. */
    std::function<bool (const juce::String& what)> confirmDelete;

    /** Runs one tool call. Returns { ok: true, ... } or { ok: false, error }, never throws. */
    juce::var run (const juce::String& tool, const juce::var& args);

    /** Whether a tool takes too long to wait for on the message thread (it renders the song). run()
        refuses it: start() is for those, and does any other tool too, at once. */
    static bool isSlow (const juce::String& tool);
    /** Runs one tool call and gives its result to `done`, at once or when it has one: this runner may
        be gone by then (the turn was ended meanwhile). */
    void start (const juce::String& tool, const juce::var& args, std::function<void (juce::var)> done);

    /** What the user is looking at (the chat panel sends it): transform_notes "selection". */
    Focus focus;

    /** Ids of the tracks and clips this runner made (one turn's work). */
    const juce::StringArray& made() const noexcept    { return madeIds; }

private:
    Commands& commands;
    juce::StringArray madeIds;

    juce::var state();

    /** The user's voices whose folders are there, each under a name of its own. */
    struct Voice { juce::String name, kind, path; };
    std::vector<Voice> usableVoices();
    juce::var call (const juce::var& command);
    /** One of the user's plugins by its id, an instrument or an effect as asked; throws if there is none. */
    juce::var findPlugin (const juce::String& id, bool instrument);
    juce::var runChecked (const juce::String& tool, const juce::var& args);
    juce::var transform (const juce::var& args);
    /** measure_sound's command, in seconds and track ids. Throws what is wrong with the arguments. */
    juce::var measureCommand (const juce::var& args);
};

} // namespace label::ai
