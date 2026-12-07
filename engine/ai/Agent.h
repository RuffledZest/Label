#pragma once

#include "ai/Provider.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

/** The assistant's loop (docs/plan-ai.md step 3): the user's message goes to their AI with
    Label's tools; the AI's tool calls run in Label (one undo step for the whole request); their
    results go back; until the AI answers without tools, the user stops it, or 25 rounds pass.

    The network runs on the agent's own thread; tools run on the message thread (Session's, as
    every command does). The chat panel hears about it through events:

    - ai.text     { text }                    the answer so far (replace, don't append)
    - ai.tool     { name, args, ok, error }   a tool the AI used, and how it went
    - ai.confirm  { id, question }            the AI wants to delete the user's own work: answer
                                              with confirm(id, yes)
    - ai.done     { error?, stopped?, refused? }
    - ai.busy     { busy }

    In plain C++ terms: the worker is a std::thread; a tool call is posted to the message thread
    and the worker waits for it in short slices, so Stop (or Label closing) never leaves it waiting
    on a message thread that is busy destroying the agent. */
namespace label::ai
{

class Agent final
{
public:
    /** What the agent needs from Label. All called on the message thread. */
    struct Host
    {
        std::function<juce::String (const juce::String& asked, const juce::var& focus)> beginTurn;   // {} or why not
        /** The song and what the user is looking at, for the AI (ai/Harness describeContext). */
        std::function<juce::String (const juce::var& focus)> context;
        std::function<juce::var (const juce::String& tool, const juce::var& args, bool confirmed)> runTool;
        std::function<void()> endTurn;
        std::function<void (const juce::Identifier& event, const juce::var& payload)> emit;
    };

    explicit Agent (Host);
    ~Agent();

    /** Message thread. Starts answering; returns why it can't, or {}. A new provider (settings or
        key) starts a new conversation. */
    juce::String ask (const juce::String& text, const ProviderSettings&, const juce::String& apiKey,
                      const juce::var& focus = {}, std::shared_ptr<Http> = nullptr);

    void stop();
    void confirm (int id, bool yes);
    /** Forgets the conversation (a new chat). Not while busy. */
    void reset();
    bool isBusy() const noexcept    { return busy.load(); }

    static constexpr int maxRounds = 25;

    /** What Label tells the AI about itself (exposed for tests). */
    static juce::String systemPrompt();

private:
    Host host;
    std::unique_ptr<Conversation> conversation;
    juce::String conversationFor; // which provider/model/key it was made for
    std::thread worker;
    std::atomic<bool> busy { false }, cancel { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    struct Question;
    std::shared_ptr<Question> pendingQuestion;
    std::mutex questionLock;
    int nextQuestion = 1;

    void run (juce::String text, juce::var focus);
    /** Runs `f` on the message thread and waits for it (false: stopped, or Label is closing). */
    bool onMessageThread (std::function<void()> f);
    void emit (const juce::Identifier&, juce::var payload);
    bool askUser (const juce::String& question);
};

} // namespace label::ai
