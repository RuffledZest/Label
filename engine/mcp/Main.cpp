// LabelMCP (docs/plan-ai.md step 4): lets the user's own AI agent (Claude Code, Codex, ...) use
// Label's tools. The agent starts this helper and speaks MCP to it over stdin/stdout (JSON-RPC,
// one message per line); the helper passes tool calls to the running Label over a named pipe
// (ai/AgentPipe.h), which Label opens only while the user allows agents. No network port.
//
// The tool list is served even when Label isn't open (the same catalogue Label has, so the agent
// sees the server as healthy); calls then say how to open it. An agent's run of calls is one undo
// step in Label ("AI: <agent>"), ended after two quiet minutes (agents think for tens of seconds
// between calls), or sooner by Label when the user edits or undoes something themselves; the
// agent's next call then starts a new step.
//
// In plain C++ terms: the main thread reads stdin line by line; replies from Label arrive on the
// pipe's own thread and wake the waiting request (a map of pending ids, like VoiceHost).

#include "ai/AgentPipe.h"
#include "ai/Tools.h"

#include <atomic>
#include <condition_variable>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#if JUCE_WINDOWS
 #include <fcntl.h>
 #include <io.h>
 #include <process.h>
#else
 #include <unistd.h>
#endif

namespace
{
    using juce::var;

    var object (std::initializer_list<std::pair<juce::Identifier, var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [name, value] : fields)
            o->setProperty (name, value);
        return var (o);
    }

    /** This helper's process id: how Label tells whose turn is open (AgentPipe). */
    int currentPid()
    {
       #if JUCE_WINDOWS
        return _getpid();
       #else
        return (int) getpid();
       #endif
    }

    std::mutex outLock;

    void write (const var& message)
    {
        const auto text = juce::JSON::toString (message, true).toStdString();
        const std::scoped_lock sl (outLock);
        std::cout << text << '\n' << std::flush;
    }

    void respond (const var& id, const var& result)    { write (object ({ { "jsonrpc", "2.0" }, { "id", id }, { "result", result } })); }

    void respondError (const var& id, int code, const juce::String& message)
    {
        write (object ({ { "jsonrpc", "2.0" }, { "id", id }, { "error", object ({ { "code", code }, { "message", message } }) } }));
    }

    //==========================================================================
    /** The connection to Label: request/reply by id. */
    class Label final : private juce::InterprocessConnection
    {
    public:
        Label() : InterprocessConnection (false) {}
        ~Label() override    { disconnect(); }

        bool connect()
        {
            if (isConnected())
                return true;
            return connectToPipe (label::ai::AgentPipe::pipeName(), 3000);
        }

        /** Sends a command and waits for Label's reply; an invalid var if Label didn't answer. */
        var send (const var& command, int timeoutMs = 60000)
        {
            int id;
            auto pending = std::make_shared<Pending>();
            {
                const std::scoped_lock sl (lock);
                id = ++lastId;
                waiting[id] = pending;
            }

            const auto text = juce::JSON::toString (object ({ { "id", id }, { "command", command } }), true);
            var reply;
            {
                std::unique_lock ul (lock);
                if (sendMessage ({ text.toRawUTF8(), text.getNumBytesAsUTF8() }))
                    pending->ready.wait_for (ul, std::chrono::milliseconds (timeoutMs), [&] { return pending->done; });
                reply = pending->reply;
                waiting.erase (id);
            }
            return reply;
        }

    private:
        struct Pending
        {
            std::condition_variable ready;
            bool done = false;
            var reply;
        };

        std::mutex lock;
        std::map<int, std::shared_ptr<Pending>> waiting;
        int lastId = 0;

        void connectionMade() override {}

        void connectionLost() override
        {
            const std::scoped_lock sl (lock);
            for (auto& [id, p] : waiting)
            {
                p->done = true;
                p->ready.notify_all();
            }
        }

        void messageReceived (const juce::MemoryBlock& data) override
        {
            const auto message = juce::JSON::parse (data.toString());
            const std::scoped_lock sl (lock);
            if (const auto found = waiting.find ((int) message["id"]); found != waiting.end())
            {
                found->second->reply = message["reply"];
                found->second->done = true;
                found->second->ready.notify_all();
            }
        }
    };

    const juce::String notOpen = "Label isn't open, or isn't letting AI agents in. Open Label, and in the Assistant's settings turn on "
                                 "\"Let AI agents on this computer use Label\". Then try again.";

    //==========================================================================
    class Server
    {
    public:
        ~Server()
        {
            running = false;
            if (idleWatcher.joinable())
                idleWatcher.join();
            endTurn();
        }

        void start()
        {
            idleWatcher = std::thread ([this]
            {
                while (running.load())
                {
                    std::this_thread::sleep_for (std::chrono::milliseconds (250));
                    const std::scoped_lock sl (turnLock);
                    if (turnOpen && juce::Time::getMillisecondCounter() - lastCall > idleMs)
                        endTurnLocked();
                }
            });
        }

        void handle (const var& message)
        {
            const auto method = message["method"].toString();
            const auto& id = message["id"];
            const auto isRequest = ! id.isVoid();

            if (method == "initialize")
            {
                agent = message["params"]["clientInfo"]["name"].toString();
                const auto asked = message["params"]["protocolVersion"].toString();
                const juce::StringArray known { "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05" };
                return respond (id, object ({
                    { "protocolVersion", known.contains (asked) ? asked : known[1] },
                    { "capabilities", object ({ { "tools", object ({ { "listChanged", false } }) } }) },
                    { "serverInfo", object ({ { "name", "label" }, { "title", LABEL_PRODUCT_NAME }, { "version", LABEL_PRODUCT_VERSION } }) },
                    { "instructions", label::ai::guidance() } }));
            }

            if (method == "ping")
                return respond (id, object ({}));

            if (method == "tools/list")
            {
                juce::Array<var> list;
                for (const auto& t : label::ai::tools())
                    list.add (object ({ { "name", t.name }, { "description", t.description }, { "inputSchema", t.input } }));
                return respond (id, object ({ { "tools", list } }));
            }

            if (method == "tools/call")
                return respond (id, call (message["params"]["name"].toString(), message["params"]["arguments"]));

            if (isRequest)
                respondError (id, -32601, "Label's MCP server doesn't know \"" + method + "\".");
            // Notifications (initialized, cancelled, ...) need no answer.
        }

    private:
        Label label;
        juce::String agent;
        std::mutex turnLock;
        bool turnOpen = false;
        juce::uint32 lastCall = 0;
        static constexpr juce::uint32 idleMs = 120000;
        std::atomic<bool> running { true };
        std::thread idleWatcher;

        static var result (const juce::String& text, bool isError)
        {
            return object ({ { "content", juce::Array<var> { object ({ { "type", "text" }, { "text", text } }) } }, { "isError", isError } });
        }

        void endTurnLocked()
        {
            if (turnOpen)
                label.send (object ({ { "type", "ai.endTurn" } }), 5000);
            turnOpen = false;
        }

        void endTurn()
        {
            const std::scoped_lock sl (turnLock);
            endTurnLocked();
        }

        var call (const juce::String& tool, const var& args)
        {
            const std::scoped_lock sl (turnLock);

            if (! label.connect())
            {
                turnOpen = false;
                return result (notOpen, true);
            }

            const auto begin = [this]() -> juce::String
            {
                label.send (object ({ { "type", "agents.hello" }, { "name", agent }, { "pid", currentPid() } }), 5000);
                const auto begun = label.send (object ({ { "type", "ai.beginTurn" }, { "turn", agent.isNotEmpty() ? agent : juce::String ("an agent") } }), 5000);
                if (! (bool) begun["ok"])
                    return begun.isVoid() ? notOpen : "Label is busy (" + begun["error"].toString() + "). Try again in a moment.";
                turnOpen = true;
                return {};
            };

            if (! turnOpen)
                if (const auto problem = begin(); problem.isNotEmpty())
                    return result (problem, true);

            // One that renders the song can take minutes: a long song, vocals still to be sung.
            const auto timeoutMs = label::ai::ToolRunner::isSlow (tool) ? 1800000 : 60000;
            const auto send = [&] { return label.send (object ({ { "type", "ai.call" }, { "name", tool }, { "args", args.isObject() ? args : object ({}) } }), timeoutMs); };
            lastCall = juce::Time::getMillisecondCounter();
            auto reply = send();

            // Label ended the step (the user edited or undid something meanwhile): a new one.
            if (reply["code"].toString() == "noTurn")
            {
                turnOpen = false;
                if (const auto problem = begin(); problem.isNotEmpty())
                    return result (problem, true);
                reply = send();
            }
            lastCall = juce::Time::getMillisecondCounter();

            if (reply.isVoid())
            {
                turnOpen = false;
                return result (notOpen, true);
            }

            if (! (bool) reply["ok"])
                return result (reply["error"].toString(), true);

            const auto& r = reply["result"];
            if ((bool) r["needsConfirmation"])
            {
                if (r["confirm"]["verb"].toString() == "unpack")
                    return result ("Label doesn't let outside agents unpack the user's own folders. Ask the user to unpack it in Label "
                                   "if they want it gone (its tracks stay).", true);
                return result ("Label doesn't let outside agents delete the user's own tracks or clips. Ask the user to delete it in Label "
                               "if they want it gone.", true);
            }

            return result (juce::JSON::toString (r, true), ! (bool) r["ok"]);
        }
    };
}

int main()
{
   #if JUCE_WINDOWS
    // Lines exactly as sent: no CR/LF translation on the protocol's pipes.
    _setmode (_fileno (stdin), _O_BINARY);
    _setmode (_fileno (stdout), _O_BINARY);
   #endif
    std::ios::sync_with_stdio (false);

    const juce::ScopedJuceInitialiser_GUI juceStatics; // the pipe needs JUCE's statics, not its message loop

    Server server;
    server.start();

    std::string line;
    while (std::getline (std::cin, line))
    {
        if (! line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;

        var message;
        if (juce::JSON::parse (juce::String::fromUTF8 (line.data(), (int) line.size()), message).failed() || ! message.isObject())
        {
            respondError ({}, -32700, "That wasn't JSON.");
            continue;
        }

        server.handle (message);
    }

    return 0;
}
