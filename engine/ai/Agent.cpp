#include "ai/Agent.h"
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

juce::String Agent::ask (const juce::String& text, const ProviderSettings& settings, const juce::String& apiKey, const juce::var& focus,
                         std::shared_ptr<Http> http)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (busy.load())
        return "The assistant is still working on the last request.";
    if (text.trim().isEmpty())
        return "Type what you'd like first.";
    if (settings.model.trim().isEmpty())
        return "Choose a model in the assistant's settings first.";
    if (apiKey.isEmpty() && settings.protocol == "anthropic")
        return "Add your Anthropic key in the assistant's settings first.";

    // A different provider, model or key starts a new conversation (histories don't carry across).
    const auto key = settings.protocol + "|" + settings.baseUrl + "|" + settings.model + "|" + settings.effort + "|"
                   + juce::String::toHexString (apiKey.hashCode64());
    if (conversation == nullptr || key != conversationFor)
    {
        conversation = makeConversation (settings, apiKey, systemPrompt(), describeTools(), std::move (http));
        conversationFor = key;
    }

    if (worker.joinable())
        worker.join();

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

void Agent::reset()
{
    if (! busy.load())
    {
        conversation.reset();
        conversationFor.clear();
    }
}

bool Agent::askUser (const juce::String& question)
{
    auto q = std::make_shared<Question>();
    {
        const std::scoped_lock sl (questionLock);
        q->id = nextQuestion++;
        pendingQuestion = q;
    }

    emit ("ai.confirm", object ({ { "id", q->id }, { "question", question } }));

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

    // The song as it is now, and what the user is looking at, go with the request: "this",
    // "here" and "the chorus" then mean something without the AI having to look first. Each
    // request carries its own (the history is never edited: Anthropic's thinking blocks need it
    // left as it was).
    juce::String context;
    onMessageThread ([&] { if (host.context != nullptr) context = host.context (focus); });
    conversation->addUserText (context.isNotEmpty() ? "<song>\n" + context + "\n</song>\n\n" + text : text);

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

    for (int round = 0; error.isEmpty() && ! cancel.load(); ++round)
    {
        if (round >= maxRounds)
        {
            error = "The assistant stopped after " + juce::String (maxRounds) + " rounds of tools. Ask it to carry on if you like.";
            break;
        }

        const auto turn = conversation->next (onText, cancel);
        emit ("ai.text", object ({ { "text", turn.text } }));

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
                    if (! onMessageThread ([&] { result = host.runTool (call.name, call.args, confirmed); }))
                        result = object ({ { "ok", false }, { "error", "Stopped." } });

                    if (attempt == 0 && (bool) result["needsConfirmation"])
                    {
                        const auto what = result["error"].toString().fromFirstOccurrenceOf ("delete ", false, false).upToLastOccurrenceOf (".", false, false);
                        if (askUser ("The assistant wants to delete " + what + ". Delete it?"))
                        {
                            confirmed = true;
                            continue;
                        }
                    }
                    break;
                }
            }

            emit ("ai.tool", object ({ { "name", call.name }, { "args", call.args }, { "ok", result["ok"] }, { "error", result["error"] } }));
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

    busy = false;
    emit ("ai.busy", object ({ { "busy", false } }));
    emit ("ai.done", done);
}

} // namespace label::ai
