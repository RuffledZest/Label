#pragma once

#include "ai/Provider.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <mutex>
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
    - ai.note     { text }                    the AI got Label's summary of the chat so far instead
                                              of the whole of it (shown before the current request)
    - ai.done     { error?, stopped?, refused? }
    - ai.busy     { busy }

    The chat is kept per song (ai/Chat.h): chat() is what to save, loadChat() puts a song's back.
    The same AI carries on the saved conversation as it was; a different AI, or a chat grown past
    what the model can read, starts afresh from Label's summary of it.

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
        /** Gives the tool's result to `done`, at once or, for one that renders the song, when it is ready. */
        std::function<void (const juce::String& tool, const juce::var& args, bool confirmed, std::function<void (juce::var)> done)> runTool;
        /** The user stopped the assistant while such a tool was at work. */
        std::function<void()> stopTool;
        std::function<void()> endTurn;
        std::function<void (const juce::Identifier& event, const juce::var& payload)> emit;
    };

    explicit Agent (Host);
    ~Agent();

    /** Message thread. Starts answering; returns why it can't, or {}. Another key carries the
        conversation on; another provider or model starts afresh from a summary of it. */
    juce::String ask (const juce::String& text, const ProviderSettings&, const juce::String& key,
                      const juce::var& focus = {}, std::shared_ptr<Http> = nullptr);

    void stop();
    void confirm (int id, bool yes);
    /** Forgets the chat (New chat). Not while busy. */
    void newChat();
    bool isBusy() const noexcept    { return busy.load(); }

    /** The chat to keep with the song: { provider, history, transcript } (a copy). */
    juce::var chat() const;
    /** What the chat panel shows (a copy). */
    juce::var transcript() const;
    /** Takes a song's saved chat ({} for none). While a request runs it is stopped, and the chat
        is taken when it has finished. */
    void loadChat (const juce::var&);

    static constexpr int maxRounds = 25;

    /** What Label tells the AI about itself (exposed for tests). */
    static juce::String systemPrompt();

private:
    Host host;
    std::unique_ptr<Conversation> conversation;  // the worker's while busy
    juce::String conversationFor;                 // which provider/model/effort/key it was made for
    ProviderSettings settings;                    // the current request's (a restart needs them)
    juce::String apiKey;
    std::shared_ptr<Http> http;
    bool freshFromSummary = false;                // the next request starts from the summary

    // The chat as kept (chatLock): the transcript, and the history as of the last finished
    // request with the provider it is for.
    mutable std::mutex chatLock;
    juce::Array<juce::var> entries;
    juce::var history;
    juce::String historyFor;
    juce::var pendingChat;                        // loadChat while busy
    bool hasPendingChat = false;
    std::thread worker;
    std::atomic<bool> busy { false }, cancel { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    struct Question;
    std::shared_ptr<Question> pendingQuestion;
    std::mutex questionLock;
    int nextQuestion = 1;

    void run (juce::String text, juce::var focus);
    void applyChat (const juce::var&);            // chatLock held
    /** A fresh conversation whose first message is Label's summary of the chat so far. */
    juce::String restartFromSummary (const juce::String& why);
    /** Runs `f` on the message thread and waits for it (false: stopped, or Label is closing). */
    bool onMessageThread (std::function<void()> f);
    /** Runs one tool on the message thread and waits for its result, or for Stop. */
    juce::var runTool (const juce::String& tool, const juce::var& args, bool confirmed);
    void emit (const juce::Identifier&, juce::var payload);
    /** action: the yes button's label ("Delete", "Unpack"). */
    bool askUser (const juce::String& question, const juce::String& action);
};

} // namespace label::ai
