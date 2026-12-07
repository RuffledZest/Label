#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

/** Talking to the user's AI (docs/plan-ai.md, step 2). Two protocols cover the providers the
    owner chose: Anthropic's Messages API, and the OpenAI-compatible chat API (OpenAI, Gemini's
    OpenAI endpoint, Qwen, Ollama, LM Studio).

    Each conversation keeps its history in its provider's own format, exactly as the provider sent
    it: Anthropic's thinking blocks, for one, must go back unchanged on the next request, so nothing
    is converted back and forth. The agent loop (step 3) only sees text, tool calls and how the
    turn ended.

    Requests are streamed (Server-Sent Events) and blocking: call next() on a worker thread, never
    on the message thread or the audio thread.

    In plain C++ terms: Conversation is an interface (pure virtual functions) with one class per
    protocol; makeConversation picks one. The stream parsing is split out (SseParser and the
    Accumulators) so unit tests can feed recorded streams without a network. */
namespace label::ai
{

struct ProviderSettings
{
    juce::String protocol;   // "anthropic" or "openai"
    juce::String baseUrl;    // e.g. https://api.anthropic.com, https://api.openai.com/v1, http://localhost:11434/v1
    juce::String model;      // e.g. claude-opus-5-5
    juce::String effort;     // Anthropic: low/medium/high/xhigh/max (empty: the model's default)
    int maxTokens = 64000;
    bool fallback = true;    // Anthropic: retry a safety decline on another Claude model (server-side)
};

/** The defaults Label offers for a protocol (base URL, model). */
ProviderSettings defaultsFor (const juce::String& protocol);

struct ToolCall
{
    juce::String id, name;
    juce::var args;            // the parsed arguments (an object)
    bool argsValid = true;     // false: the arguments weren't valid JSON (cut off, or garbled)
};

/** Tokens the provider counted for a turn (what it bills), when it says. */
struct Usage
{
    int input = 0;        // read at the full price
    int cacheRead = 0;    // read from the prompt cache
    int cacheWrite = 0;   // written to the prompt cache
    int output = 0;       // written by the model, thinking included

    Usage& operator+= (const Usage& o) noexcept { input += o.input; cacheRead += o.cacheRead; cacheWrite += o.cacheWrite; output += o.output; return *this; }
    bool any() const noexcept                   { return input + cacheRead + cacheWrite + output > 0; }
};

struct Turn
{
    juce::String text;                  // what the AI said, if anything
    std::vector<ToolCall> calls;        // tools it asked for, in order
    juce::String stopReason;            // end_turn, tool_use, max_tokens, refusal, pause_turn, stop, length, ...
    juce::String error;                 // set: the request failed (in words for the user)
    bool tooLong = false;               // the provider refused the request as more than the model can read
    Usage usage;                        // what this turn cost, if the provider said
    bool wantsTools() const             { return error.isEmpty() && ! calls.empty() && stopReason != "max_tokens" && stopReason != "refusal" && stopReason != "length"; }
};

/** A tool's result for the AI: the runner's JSON reply, and whether it failed. */
struct ToolResult
{
    juce::String callId;
    juce::var result;
    bool isError = false;
};

/** What a request needs to go over the network: tests and the mock server swap it. */
struct Http
{
    virtual ~Http() = default;

    struct Response
    {
        int status = 0;
        juce::String error;       // couldn't connect, or cancelled
        juce::String body;        // the whole body when the status isn't 200 (an error's JSON)
    };

    /** POSTs `body` and hands each line of a 200 response to `onLine` as it arrives (SSE). */
    virtual Response postStreaming (const juce::String& url, const juce::StringPairArray& headers, const juce::String& body,
                                    const std::function<void (const juce::String& line)>& onLine,
                                    const std::atomic<bool>& cancel) = 0;
};

/** JUCE's HTTP(S) (WinINet on Windows, NSURLSession on macOS, libcurl on Linux). */
std::unique_ptr<Http> makeHttp();

class Conversation
{
public:
    virtual ~Conversation() = default;

    virtual void addUserText (const juce::String&) = 0;

    /** Asks the AI for its next turn, streaming its text to `onText` as it arrives, and keeps the
        turn in the history. Blocking; retries an overloaded or rate-limited provider twice. */
    virtual Turn next (const std::function<void (const juce::String& textSoFar)>& onText, const std::atomic<bool>& cancel) = 0;

    /** The results of the last turn's tool calls, all of them, in one go. */
    virtual void addToolResults (const std::vector<ToolResult>&) = 0;

    /** The history, in the provider's format (tests, and saving a chat with its song). */
    virtual juce::var history() const = 0;

    /** Carries on a saved history (from history() of a conversation with the same protocol,
        address and model). An OpenAI-compatible history's instructions become today's. */
    virtual void restore (const juce::var& history) = 0;
};

/** `tools`: ai::describeTools(). `apiKey` may be empty for local models. */
std::unique_ptr<Conversation> makeConversation (const ProviderSettings&, const juce::String& apiKey, const juce::String& system,
                                                const juce::var& tools, std::shared_ptr<Http> = nullptr);

//==============================================================================
// The pieces, public for the unit tests.

/** Splits Server-Sent Events into (event, data) pairs, line by line. */
class SseParser
{
public:
    /** Feeds one line (without its line ending). Calls `onEvent` when a blank line ends an event. */
    void line (const juce::String&, const std::function<void (const juce::String& event, const juce::String& data)>& onEvent);

private:
    juce::String event, data;
};

/** Builds one Anthropic assistant message from its stream events, block by block. */
class AnthropicAccumulator
{
public:
    void apply (const juce::var& event);

    juce::var message() const;     // { role: "assistant", content: [...] } exactly as streamed
    Turn turn() const;
    juce::String text() const;
    bool finished() const noexcept    { return stopped; }
    juce::String streamError() const  { return error; }

private:
    juce::Array<juce::var> blocks;
    juce::StringArray partialJson;    // per block: tool input as it streams
    juce::String stopReason, error;
    bool stopped = false;
    Usage usage;
};

/** Builds one OpenAI-compatible assistant message from its chunks. */
class OpenAiAccumulator
{
public:
    void apply (const juce::var& chunk);
    void done()                        { finishedStream = true; }

    juce::var message() const;
    Turn turn() const;
    juce::String text() const          { return content; }
    bool finished() const noexcept     { return finishedStream || finishReason.isNotEmpty(); }

private:
    struct Call { juce::String id, name, arguments; };
    std::vector<Call> calls;           // by the chunks' "index"
    juce::String content, finishReason;
    bool finishedStream = false;
    Usage usage;
};

/** Whether a failed request's status and body say it was longer than the model can read
    (Anthropic's "prompt is too long", OpenAI's context_length_exceeded, local servers' wording). */
bool saysTooLong (int status, const juce::String& body);

/** Parses tool arguments; an empty string is {} and anything else invalid sets valid = false. */
juce::var parseArguments (const juce::String& json, bool& valid);

} // namespace label::ai
