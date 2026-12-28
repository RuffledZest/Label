#pragma once

#include <juce_events/juce_events.h>

#include <functional>

#if ! JUCE_WINDOWS
 #include <signal.h>
#endif

/** The door LabelMCP comes through (docs/plan-ai.md step 4): a named pipe, open only while the
    user lets AI agents on this computer use Label (the assistant's settings). Each message is
    { id, command }; the reply goes back as { id, reply }.

    Only the AI tool commands pass (the same tools the chat panel's AI gets); nothing else of
    Label's (no opening, saving, exporting or settings) is reachable through it. No network: a
    named pipe is local to the machine, and its name includes the user's.

    In plain C++ terms: InterprocessConnection with callbacks on the message thread, so commands
    run there like the UI's; one agent at a time: when it disconnects, the pipe is made again
    for the next. */
namespace label::ai
{

class AgentPipe final : private juce::InterprocessConnection
{
public:
    using Handle = std::function<void (const juce::String& type, const juce::var& command, std::function<void (juce::var)> reply)>;

    explicit AgentPipe (Handle h) : InterprocessConnection (true), handle (std::move (h)) {}
    ~AgentPipe() override    { stop(); }

    static juce::String pipeName()
    {
        return juce::String (LABEL_PRODUCT_NAME) + "-" + juce::SystemStats::getLogonName() + "-agents";
    }

    /** The commands an agent may send. */
    static bool allowed (const juce::String& type)
    {
        return type == "ai.tools" || type == "ai.beginTurn" || type == "ai.call" || type == "ai.endTurn" || type == "agents.hello";
    }

    void start()
    {
        open = true;
        listen();
    }

    void stop()
    {
        open = false;
        disconnect();
    }

    bool isOpen() const noexcept    { return open; }

private:
    Handle handle;
    bool open = false;
    juce::String agentName;
    int agentPid = 0;  // the helper that said hello last
    int turnPid = 0;   // the one that began the last turn; 0: ended

    /** Whether helper `pid` may still be at its turn when helper `caller` says hello. */
    static bool isWorking ([[maybe_unused]] int pid, [[maybe_unused]] int caller)
    {
       #if JUCE_WINDOWS
        return false; // the pipe takes one agent at a time: a new one means the last has gone
       #else
        return pid != caller && ::kill (pid, 0) == 0; // several can have the pipe open at once
       #endif
    }

    void listen()
    {
        if (open)
            createPipe (pipeName(), -1, false);
    }

    void connectionMade() override {}

    void connectionLost() override
    {
        // The agent left (or crashed): its turn ends, and the pipe waits for the next one.
        if (handle != nullptr)
            handle ("ai.endTurn", juce::var (new juce::DynamicObject()), [] (juce::var) {});

        juce::MessageManager::callAsync ([safe = juce::WeakReference<AgentPipe> (this)]
        {
            if (safe != nullptr)
                safe->listen();
        });
    }

    void messageReceived (const juce::MemoryBlock& data) override
    {
        const auto message = juce::JSON::parse (data.toString());
        const auto id = message["id"];
        const auto& command = message["command"];
        const auto type = command["type"].toString();

        const auto answer = [this, id] (juce::var reply)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", id);
            o->setProperty ("reply", reply);
            const auto text = juce::JSON::toString (juce::var (o), true);
            sendMessage ({ text.toRawUTF8(), text.getNumBytesAsUTF8() });
        };

        const auto failure = [] (const juce::String& error)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("ok", false);
            o->setProperty ("error", error);
            return juce::var (o);
        };

        if (! allowed (type))
            return answer (failure ("Label doesn't let agents do that (" + type + ")."));

        if (type == "agents.hello")
        {
            // An agent says hello before each turn it begins. One that was killed never ended its
            // own, and on Windows nothing else tells Label: JUCE's pipe waits for the next agent by
            // itself when one goes, without calling connectionLost.
            // (Session keeps the chat panel's own turn: ai.endTurn is refused while it works.)
            agentPid = (int) command["pid"];
            if (turnPid != 0 && ! isWorking (turnPid, agentPid) && handle != nullptr)
                handle ("ai.endTurn", juce::var (new juce::DynamicObject()), [] (juce::var) {});

            agentName = command["name"].toString();
            auto* o = new juce::DynamicObject();
            o->setProperty ("ok", true);
            o->setProperty ("name", LABEL_PRODUCT_NAME);
            o->setProperty ("version", LABEL_PRODUCT_VERSION);
            return answer (juce::var (o));
        }

        // Outside agents never delete the user's own work: Label can't ask the user through
        // someone else's chat window. (The runner refuses those deletes as needsConfirmation.)
        auto safe = command;
        if (auto* d = safe.getDynamicObject())
            d->removeProperty ("confirmDeletes");

        if (type == "ai.beginTurn" || type == "ai.endTurn")
            turnPid = type == "ai.beginTurn" ? agentPid : 0;

        handle (type, safe, answer);
    }

    JUCE_DECLARE_WEAK_REFERENCEABLE (AgentPipe)
};

} // namespace label::ai
