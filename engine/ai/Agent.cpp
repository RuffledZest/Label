#include "ai/Agent.h"
#include "ai/Chat.h"
#include "ai/Tools.h"

namespace label::ai
{

namespace
{
    juce::var object (std::initializer_list<std::pair<juce::Identifier, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [name, value] : fields)
            o->setProperty (name, value);
        return juce::var (o);
    }

    /** A deep copy (the worker changes the entries of a running request). */
    juce::var copyOf (const juce::var& v)    { return juce::JSON::parse (juce::JSON::toString (v, true)); }

    void setOn (const juce::var& o, const juce::Identifier& name, const juce::var& value)
    {
        if (auto* d = o.getDynamicObject())
            d->setProperty (name, value);
    }
}

struct Agent::Question
{
    int id = 0;
    juce::WaitableEvent answered;
    std::atomic<bool> yes { false };
};

juce::String Agent::systemPrompt()    { return guidance(); }

Agent::Agent (Host h) : host (std::move (h)) {}

Agent::~Agent()
{
    alive->store (false);
    stop();
    if (worker.joinable())
        worker.join();
}

void Agent::emit (const juce::Identifier& event, juce::var payload)
{
    // From any thread: events go out on the message thread, and never after the agent is gone.
    juce::MessageManager::callAsync ([alive = alive, emit = host.emit, event, payload]
    {
        if (alive->load() && emit != nullptr)
            emit (event, payload);
    });
}

bool Agent::onMessageThread (std::function<void()> f)
{
    auto done = std::make_shared<juce::WaitableEvent>();
    juce::MessageManager::callAsync ([alive = alive, f = std::move (f), done]
    {
        if (alive->load())
            f();
        done->signal();
    });

    while (! done->wait (50))
        if (! alive->load())
            return false;

    return alive->load();
}

juce::var Agent::runTool (const juce::String& tool, const juce::var& args, bool confirmed)
{
    struct Answer
    {
        juce::WaitableEvent ready;
        juce::var result;
    };
    // Shared: a slow tool can answer after this thread has stopped waiting for it.
    const auto answer = std::make_shared<Answer>();
    const auto stopped = [] (const char* why) { return object ({ { "ok", false }, { "error", why } }); };

    if (! onMessageThread ([this, answer, tool, args, confirmed]
        {
            host.runTool (tool, args, confirmed, [answer] (juce::var result)
            {
                answer->result = std::move (result);
                answer->ready.signal();
            });
        }))
        return stopped ("Stopped.");

    while (! answer->ready.wait (50))
    {
        if (! alive->load())
            return stopped ("Stopped.");

        if (cancel.load())
        {
            onMessageThread ([this] { if (host.stopTool != nullptr) host.stopTool(); });
            return stopped ("The user stopped the assistant.");
        }
    }

    return answer->result;
}

juce::String Agent::ask (const juce::String& text, const ProviderSettings& chosen, const juce::String& key, const juce::var& focus,
                         std::shared_ptr<Http> through)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (busy.load())
        return "The assistant is still working on the last request.";
    if (text.trim().isEmpty())
        return "Type what you'd like first.";
    if (chosen.model.trim().isEmpty())
        return "Choose a model in the assistant's settings first.";
    if (key.isEmpty() && chosen.protocol == "anthropic")
        return "Add your Anthropic key in the assistant's settings first.";

    if (worker.joinable())
        worker.join();

    {
        const std::scoped_lock sl (chatLock);
        if (hasPendingChat)
            applyChat (pendingChat);
    }

    // Another key (or effort) carries the conversation on; another provider or model can't take
    // its history (thinking blocks, tool ids), so it starts afresh from Label's summary.
    const auto provider = chat::providerKey (chosen);
    const auto conversationKey = provider + "|" + chosen.effort + "|" + juce::String::toHexString (key.hashCode64());
    if (conversation == nullptr || conversationKey != conversationFor)
    {
        conversation = makeConversation (chosen, key, systemPrompt(), describeTools(), through);
        conversationFor = conversationKey;

        const std::scoped_lock sl (chatLock);
        if (historyFor == provider && history.size() > 0)
            conversation->restore (history);
        else
            freshFromSummary = ! entries.isEmpty();
    }

    settings = chosen;
    apiKey = key;
    http = through;

    cancel = false;
    busy = true;
    host.emit ("ai.busy", object ({ { "busy", true } }));
    worker = std::thread ([this, text, focus] { run (text, focus); });
    return {};
}

void Agent::stop()
{
    cancel = true;
    const std::scoped_lock sl (questionLock);
    if (pendingQuestion != nullptr)
        pendingQuestion->answered.signal();
}

void Agent::confirm (int id, bool yes)
{
    const std::scoped_lock sl (questionLock);
    if (pendingQuestion != nullptr && pendingQuestion->id == id)
    {
        pendingQuestion->yes = yes;
        pendingQuestion->answered.signal();
    }
}

void Agent::newChat()
{
    if (busy.load())
        return;

    conversation.reset();
    conversationFor.clear();
    freshFromSummary = false;

    const std::scoped_lock sl (chatLock);
    entries.clear();
    history = juce::var();
    historyFor.clear();
    pendingChat = juce::var();
    hasPendingChat = false;
}

juce::var Agent::chat() const
{
    const std::scoped_lock sl (chatLock);
    if (hasPendingChat)
        return copyOf (pendingChat);
    return copyOf (object ({ { "provider", historyFor }, { "history", history }, { "transcript", entries } }));
}

juce::var Agent::transcript() const
{
    const std::scoped_lock sl (chatLock);
    return copyOf (hasPendingChat ? pendingChat["transcript"] : juce::var (entries));
}

void Agent::loadChat (const juce::var& saved)
{
    const std::scoped_lock sl (chatLock);
    if (busy.load())
    {
        // The running request belongs to the song being left: stop it, take this when it ends.
        pendingChat = saved.isObject() ? copyOf (saved) : object ({ { "transcript", juce::Array<juce::var>() } });
        hasPendingChat = true;
        cancel = true;
        if (pendingQuestion != nullptr)
            pendingQuestion->answered.signal();
        return;
    }
    applyChat (saved);
}

void Agent::applyChat (const juce::var& saved)
{
    conversation.reset();
    conversationFor.clear();
    freshFromSummary = false;

    entries.clear();
    if (auto* list = saved["transcript"].getArray())
        for (const auto& e : *list)
            entries.add (copyOf (e));
    history = copyOf (saved["history"]);
    historyFor = saved["provider"].toString();

    pendingChat = juce::var();
    hasPendingChat = false;
}

juce::String Agent::restartFromSummary (const juce::String& why)
{
    juce::String summary;
    {
        const std::scoped_lock sl (chatLock);
        summary = chat::summarise (entries);
    }

    conversation = makeConversation (settings, apiKey, systemPrompt(), describeTools(), http);
    if (summary.isNotEmpty())
        emit ("ai.note", object ({ { "text", why } }));
    return summary;
}

bool Agent::askUser (const juce::String& question, const juce::String& action)
{
    auto q = std::make_shared<Question>();
    {
        const std::scoped_lock sl (questionLock);
        q->id = nextQuestion++;
        pendingQuestion = q;
    }

    emit ("ai.confirm", object ({ { "id", q->id }, { "question", question }, { "action", action } }));

    while (! q->answered.wait (100))
        if (cancel.load() || ! alive->load())
            break;

    const std::scoped_lock sl (questionLock);
    pendingQuestion = nullptr;
    return q->yes.load() && ! cancel.load();
}

void Agent::run (juce::String text, juce::var focus)
{
    juce::String error;
    auto refused = false;
    auto turnOpen = false;

    // A chat that has grown past what the model can read comfortably (or one carried over to
    // another AI) starts afresh from Label's own summary of it.
    juce::String why, earlier;
    if (freshFromSummary)
        why = "A different AI from here on: it was given Label's summary of the chat above.";
    else if (chat::estimateTokens (conversation->history()) > chat::tokenBudget (settings))
        why = "The chat had grown long, so from here on the AI works from Label's summary of the chat above.";
    if (why.isNotEmpty())
        earlier = restartFromSummary (why);
    freshFromSummary = false;
    auto restarted = why.isNotEmpty(); // at most once per request

    // This request in the transcript: the worker fills in the answer and the tools as they come.
    const auto answer = object ({ { "role", "assistant" }, { "text", "" }, { "tools", juce::Array<juce::var>() } });
    {
        const std::scoped_lock sl (chatLock);
        if (earlier.isNotEmpty())
            entries.add (object ({ { "role", "note" }, { "text", why } }));
        entries.add (object ({ { "role", "user" }, { "text", text } }));
        entries.add (answer);
    }

    // The song as it is now, and what the user is looking at, go with the request: "this",
    // "here" and "the chorus" then mean something without the AI having to look first. Each
    // request carries its own (the history is never edited: Anthropic's thinking blocks need it
    // left as it was).
    const auto compose = [&] (const juce::String& before, const juce::String& request)
    {
        juce::String context;
        onMessageThread ([&] { if (host.context != nullptr) context = host.context (focus); });
        return (before.isNotEmpty() ? before + "\n\n" : juce::String())
             + (context.isNotEmpty() ? "<song>\n" + context + "\n</song>\n\n" : juce::String()) + request;
    };
    conversation->addUserText (compose (earlier, text));

    // The whole request is one undo step, opened before the first tool runs.
    if (! onMessageThread ([&] { error = host.beginTurn (text, focus); }))
        error = "Stopped.";
    turnOpen = error.isEmpty();

    // The answer so far, at most ~20 times a second.
    auto lastSent = juce::Time::getMillisecondCounter() - 1000;
    const auto onText = [&] (const juce::String& soFar)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastSent >= 50)
        {
            lastSent = now;
            emit ("ai.text", object ({ { "text", soFar } }));
        }
    };

    Usage spent;   // over every round of this request, for ai.done (what it cost)
    for (int round = 0; error.isEmpty() && ! cancel.load(); ++round)
    {
        if (round >= maxRounds)
        {
            error = "The assistant stopped after " + juce::String (maxRounds) + " rounds of tools. Ask it to carry on if you like.";
            break;
        }

        const auto turn = conversation->next (onText, cancel);
        spent += turn.usage;
        emit ("ai.text", object ({ { "text", turn.text } }));
        {
            const std::scoped_lock sl (chatLock);
            setOn (answer, "text", turn.text);
        }

        if (turn.tooLong && ! restarted && ! cancel.load())
        {
            // More than the model can read: carry on from Label's summary, which includes what
            // this request has done so far. The note goes before this request, as in the panel.
            restarted = true;
            const auto summary = restartFromSummary ("The chat grew past what the AI can read, so from here on it works from Label's summary of the chat above.");
            {
                const std::scoped_lock sl (chatLock);
                entries.insert (juce::jmax (0, entries.size() - 2),
                                object ({ { "role", "note" }, { "text", "The chat grew past what the AI can read, so from here on it works from Label's summary of the chat above." } }));
            }
            conversation->addUserText (compose (summary, "Carry on with the user's latest request (the last one in <earlier-chat>; it isn't finished): " + text));
            continue;
        }

        if (turn.error.isNotEmpty())
        {
            error = turn.error;
            break;
        }

        if (turn.stopReason == "refusal")
        {
            refused = true;
            break;
        }

        if (! turn.wantsTools())
        {
            if (! turn.calls.empty())
                error = "The answer was cut off before its tools could run (it ran out of room). Try a smaller request.";
            break;
        }

        // Every call gets a result, in one go (the providers expect them together).
        std::vector<ToolResult> results;
        for (const auto& call : turn.calls)
        {
            juce::var result;

            if (cancel.load())
                result = object ({ { "ok", false }, { "error", "The user stopped the assistant." } });
            else if (! call.argsValid)
                result = object ({ { "ok", false }, { "error", "INVALID_JSON: the arguments weren't valid JSON. Send the call again." } });
            else
            {
                auto confirmed = false;
                for (int attempt = 0; attempt < 2; ++attempt)
                {
                    result = runTool (call.name, call.args, confirmed);

                    if (attempt == 0 && (bool) result["needsConfirmation"])
                    {
                        const auto& confirm = result["confirm"];
                        const auto verb = confirm["verb"].toString().isNotEmpty() ? confirm["verb"].toString() : juce::String ("delete");
                        const auto what = confirm["what"].toString().isNotEmpty()
                                              ? confirm["what"].toString()
                                              : result["error"].toString().fromFirstOccurrenceOf (verb + " ", false, false).upToLastOccurrenceOf (".", false, false);
                        const auto action = verb.substring (0, 1).toUpperCase() + verb.substring (1);
                        if (askUser ("The assistant wants to " + verb + " " + what + ". " + action + " it?", action))
                        {
                            confirmed = true;
                            continue;
                        }
                    }
                    break;
                }
            }

            const auto used = object ({ { "name", call.name }, { "args", call.args }, { "ok", result["ok"] }, { "error", result["error"] } });
            emit ("ai.tool", used);
            {
                const std::scoped_lock sl (chatLock);
                if (auto* tools = answer["tools"].getArray())
                    tools->add (copyOf (used));
            }
            results.push_back ({ call.id, result, ! (bool) result["ok"] });
        }

        conversation->addToolResults (results);
    }

    if (turnOpen)
        onMessageThread ([&] { host.endTurn(); });

    auto done = object ({});
    if (cancel.load())
        done.getDynamicObject()->setProperty ("stopped", true);
    else if (error.isNotEmpty())
        done.getDynamicObject()->setProperty ("error", error);
    if (refused)
        done.getDynamicObject()->setProperty ("refused", true);
    if (spent.any())
        done.getDynamicObject()->setProperty ("usage", object ({ { "input", spent.input }, { "cacheRead", spent.cacheRead },
                                                                 { "cacheWrite", spent.cacheWrite }, { "output", spent.output } }));

    {
        // The chat as it now stands, for saving with the song; and a song opened meanwhile gets
        // its own chat now that this request has ended.
        const std::scoped_lock sl (chatLock);
        for (const auto& name : { "stopped", "error", "refused" })
            if (done.hasProperty (name))
                setOn (answer, name, done[name]);
        history = copyOf (conversation->history());
        historyFor = chat::providerKey (settings);
        if (hasPendingChat)
            applyChat (pendingChat);
    }

    busy = false;
    emit ("ai.busy", object ({ { "busy", false } }));
    emit ("ai.done", done);
}

} // namespace label::ai
