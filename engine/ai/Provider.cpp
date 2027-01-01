#include "ai/Provider.h"

#include <thread>

namespace label::ai
{

namespace
{
    juce::var object()    { return juce::var (new juce::DynamicObject()); }

    void set (juce::var& o, const juce::Identifier& name, const juce::var& value)
    {
        if (auto* d = o.getDynamicObject())
            d->setProperty (name, value);
    }

    juce::String toJson (const juce::var& v)    { return juce::JSON::toString (v, true); }

    /** A provider's error body ({ error: { message } } in both protocols) in words. */
    juce::String describeFailure (int status, const juce::String& body, const juce::String& provider)
    {
        const auto parsed = juce::JSON::parse (body);
        auto message = parsed["error"]["message"].toString();
        if (message.isEmpty())
            message = parsed["message"].toString();

        switch (status)
        {
            case 401: case 403: return provider + " refused the key (" + juce::String (status) + "). Check it in the assistant's settings." + (message.isNotEmpty() ? " (" + message + ")" : "");
            case 404:           return provider + " doesn't know that model or address (404)." + (message.isNotEmpty() ? " (" + message + ")" : "");
            case 429:           return provider + " says to slow down (rate limit). Try again in a minute.";
            case 529:           return provider + " is overloaded right now. Try again in a minute.";
            default:            break;
        }

        return provider + " answered with an error (" + juce::String (status) + ")" + (message.isNotEmpty() ? ": " + message : ".");
    }

    bool worthRetrying (int status)    { return status == 429 || status == 500 || status == 502 || status == 503 || status == 529; }

    juce::String trimmedUrl (juce::String url)
    {
        while (url.endsWithChar ('/'))
            url = url.dropLastCharacters (1);
        return url;
    }

    //==========================================================================
    struct JuceHttp final : Http
    {
        Response postStreaming (const juce::String& url, const juce::StringPairArray& headers, const juce::String& body,
                                const std::function<void (const juce::String&)>& onLine, const std::atomic<bool>& cancel) override
        {
            Response response;
            juce::String headerText;
            for (const auto& key : headers.getAllKeys())
                headerText << key << ": " << headers[key] << "\r\n";

            const auto target = juce::URL (url).withPOSTData (body);
            auto stream = target.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                                                        .withExtraHeaders (headerText)
                                                        .withConnectionTimeoutMs (30000)
                                                        .withStatusCode (&response.status)
                                                        .withHttpRequestCmd ("POST"));

            if (stream == nullptr)
            {
                response.error = "Couldn't reach " + target.getDomain() + ". Check the address and your connection.";
                return response;
            }

            if (response.status != 200)
            {
                response.body = stream->readEntireStreamAsString();
                return response;
            }

            // Line by line as it arrives (the provider streams its answer as Server-Sent Events).
            std::string line;
            char buffer[4096];

            while (! cancel.load())
            {
                const auto got = stream->read (buffer, (int) sizeof (buffer));
                if (got <= 0)
                    break;

                for (int i = 0; i < got; ++i)
                {
                    if (buffer[i] == '\n')
                    {
                        if (! line.empty() && line.back() == '\r')
                            line.pop_back();
                        onLine (juce::String::fromUTF8 (line.data(), (int) line.size()));
                        line.clear();
                    }
                    else
                    {
                        line.push_back (buffer[i]);
                    }
                }
            }

            if (! line.empty())
                onLine (juce::String::fromUTF8 (line.data(), (int) line.size()));

            if (cancel.load())
                response.error = "Stopped.";

            return response;
        }
    };

    //==========================================================================
    /** Anthropic models that take the server-side refusal fallback (`fallbacks: "default"`). */
    bool takesFallbacks (const juce::String& model)
    {
        static const juce::StringArray models { "claude-fable-5-2", "claude-fable-5-1", "claude-opus-5-5", "claude-opus-5", "claude-sonnet-5-5" };
        return models.contains (model);
    }

    class AnthropicConversation final : public Conversation
    {
    public:
        AnthropicConversation (ProviderSettings s, juce::String key, juce::String sys, const juce::var& tools, std::shared_ptr<Http> h)
            : settings (std::move (s)), apiKey (std::move (key)), system (std::move (sys)), http (std::move (h))
        {
            // Streamed requests with our own tools: let the arguments stream as they are written.
            // The runner checks every argument itself, so nothing relies on the API's checking.
            if (auto* list = tools.getArray())
                for (const auto& t : *list)
                {
                    auto tool = object();
                    set (tool, "name", t["name"]);
                    set (tool, "description", t["description"]);
                    set (tool, "input_schema", t["input_schema"]);
                    set (tool, "eager_input_streaming", true);
                    toolList.add (tool);
                }
        }

        void addUserText (const juce::String& text) override
        {
            auto m = object();
            set (m, "role", "user");
            set (m, "content", text);
            messages.add (m);
        }

        void addToolResults (const std::vector<ToolResult>& results) override
        {
            juce::Array<juce::var> content;
            for (const auto& r : results)
            {
                auto block = object();
                set (block, "type", "tool_result");
                set (block, "tool_use_id", r.callId);
                set (block, "content", toJson (r.result));
                if (r.isError)
                    set (block, "is_error", true);
                content.add (block);
            }

            auto m = object();
            set (m, "role", "user");
            set (m, "content", content);
            messages.add (m);
        }

        juce::var history() const override    { return messages; }

        void restore (const juce::var& history) override
        {
            messages.clear();
            if (auto* list = history.getArray())
                messages.addArray (*list);
        }

        Turn next (const std::function<void (const juce::String&)>& onText, const std::atomic<bool>& cancel) override
        {
            auto body = object();
            set (body, "model", settings.model);
            set (body, "max_tokens", settings.maxTokens);
            set (body, "stream", true);
            set (body, "messages", messages);
            set (body, "tools", toolList);

            // The tools, the instructions and the conversation so far are the same on every round
            // of a request: cached, each round pays for them once instead of again and again.
            auto cache = object();
            set (cache, "type", "ephemeral");
            set (body, "cache_control", cache);

            // The tools and instructions are also the same in every chat, whatever the song: a
            // second cache point after them lets a new chat read them instead of writing them again.
            auto instructions = object();
            set (instructions, "type", "text");
            set (instructions, "text", system);
            set (instructions, "cache_control", cache);
            set (body, "system", juce::Array<juce::var> { instructions });

            if (settings.effort.isNotEmpty())
            {
                auto config = object();
                set (config, "effort", settings.effort);
                set (body, "output_config", config);
            }

            juce::StringPairArray headers;
            headers.set ("Content-Type", "application/json");
            headers.set ("anthropic-version", "2026-10-21");
            if (apiKey.isNotEmpty())
                headers.set ("x-api-key", apiKey);

            // A safety decline on the chosen model is retried on a fallback model inside the same
            // request, instead of the turn just stopping.
            if (settings.fallback && takesFallbacks (settings.model))
            {
                set (body, "fallbacks", "default");
                headers.set ("anthropic-beta", "server-side-fallback-2026-07-01");
            }

            const auto url = trimmedUrl (settings.baseUrl) + "/v1/messages";
            const auto payload = toJson (body);

            for (int attempt = 0;; ++attempt)
            {
                AnthropicAccumulator acc;
                SseParser parser;
                const auto response = http->postStreaming (url, headers, payload, [&] (const juce::String& line)
                {
                    parser.line (line, [&] (const juce::String&, const juce::String& data)
                    {
                        acc.apply (juce::JSON::parse (data));
                        if (onText != nullptr)
                            onText (acc.text());
                    });
                }, cancel);
                parser.line ({}, [&] (const juce::String&, const juce::String& data) { acc.apply (juce::JSON::parse (data)); });

                Turn turn;
                const auto streamError = acc.streamError();
                const auto retry = attempt < 2 && ! cancel.load()
                                && (worthRetrying (response.status) || streamError.startsWith ("overloaded_error") || streamError.startsWith ("api_error"));

                if (retry)
                {
                    std::this_thread::sleep_for (std::chrono::seconds (attempt == 0 ? 2 : 6));
                    continue;
                }

                if (response.error.isNotEmpty())
                    turn.error = response.error;
                else if (response.status != 200)
                {
                    turn.error = describeFailure (response.status, response.body, "Anthropic");
                    turn.tooLong = saysTooLong (response.status, response.body);
                }
                else if (streamError.isNotEmpty())
                    turn.error = "Anthropic stopped with an error: " + streamError.fromFirstOccurrenceOf (": ", false, false);
                else if (! acc.finished())
                    turn.error = "The answer was cut off before it finished.";

                if (turn.error.isNotEmpty())
                    return turn;

                messages.add (acc.message());
                return acc.turn();
            }
        }

    private:
        ProviderSettings settings;
        juce::String apiKey, system;
        std::shared_ptr<Http> http;
        juce::Array<juce::var> toolList, messages;
    };

    //==========================================================================
    class OpenAiConversation final : public Conversation
    {
    public:
        OpenAiConversation (ProviderSettings s, juce::String key, const juce::String& system, const juce::var& tools, std::shared_ptr<Http> h)
            : settings (std::move (s)), apiKey (std::move (key)), http (std::move (h))
        {
            if (auto* list = tools.getArray())
                for (const auto& t : *list)
                {
                    auto function = object();
                    set (function, "name", t["name"]);
                    set (function, "description", t["description"]);
                    set (function, "parameters", t["input_schema"]);

                    auto tool = object();
                    set (tool, "type", "function");
                    set (tool, "function", function);
                    toolList.add (tool);
                }

            auto m = object();
            set (m, "role", "system");
            set (m, "content", system);
            messages.add (m);
        }

        void addUserText (const juce::String& text) override
        {
            auto m = object();
            set (m, "role", "user");
            set (m, "content", text);
            messages.add (m);
        }

        void addToolResults (const std::vector<ToolResult>& results) override
        {
            for (const auto& r : results)
            {
                auto m = object();
                set (m, "role", "tool");
                set (m, "tool_call_id", r.callId);
                set (m, "content", toJson (r.result));
                messages.add (m);
            }
        }

        juce::var history() const override    { return messages; }

        void restore (const juce::var& history) override
        {
            // Today's instructions first, then the saved conversation without its old ones.
            const auto system = messages.getFirst();
            messages.clear();
            messages.add (system);
            if (auto* list = history.getArray())
                for (const auto& m : *list)
                    if (m["role"].toString() != "system")
                        messages.add (m);
        }

        Turn next (const std::function<void (const juce::String&)>& onText, const std::atomic<bool>& cancel) override
        {
            auto body = object();
            set (body, "model", settings.model);
            set (body, "stream", true);
            set (body, "messages", messages);
            set (body, "tools", toolList);

            juce::StringPairArray headers;
            headers.set ("Content-Type", "application/json");
            if (apiKey.isNotEmpty())
                headers.set ("Authorization", "Bearer " + apiKey);

            const auto url = trimmedUrl (settings.baseUrl) + "/chat/completions";
            const auto payload = toJson (body);

            for (int attempt = 0;; ++attempt)
            {
                OpenAiAccumulator acc;
                SseParser parser;
                juce::String streamError;
                const auto handle = [&] (const juce::String&, const juce::String& data)
                {
                    if (data.trim() == "[DONE]")
                        return acc.done();

                    const auto chunk = juce::JSON::parse (data);
                    if (chunk["error"].isObject())
                        streamError = chunk["error"]["message"].toString();
                    else
                        acc.apply (chunk);

                    if (onText != nullptr)
                        onText (acc.text());
                };

                const auto response = http->postStreaming (url, headers, payload, [&] (const juce::String& line) { parser.line (line, handle); }, cancel);
                parser.line ({}, handle);

                if (attempt < 2 && ! cancel.load() && worthRetrying (response.status))
                {
                    std::this_thread::sleep_for (std::chrono::seconds (attempt == 0 ? 2 : 6));
                    continue;
                }

                Turn turn;
                const auto provider = juce::URL (settings.baseUrl).getDomain();

                if (response.error.isNotEmpty())
                    turn.error = response.error;
                else if (response.status != 200)
                {
                    turn.error = describeFailure (response.status, response.body, provider);
                    turn.tooLong = saysTooLong (response.status, response.body);
                }
                else if (streamError.isNotEmpty())
                {
                    turn.error = provider + " stopped with an error: " + streamError;
                    turn.tooLong = saysTooLong (400, streamError);
                }
                else if (! acc.finished())
                    turn.error = "The answer was cut off before it finished.";

                if (turn.error.isNotEmpty())
                    return turn;

                messages.add (acc.message());
                return acc.turn();
            }
        }

    private:
        ProviderSettings settings;
        juce::String apiKey;
        std::shared_ptr<Http> http;
        juce::Array<juce::var> toolList, messages;
    };
}

//==============================================================================
bool saysTooLong (int status, const juce::String& body)
{
    if (status != 400 && status != 413)
        return false;

    const auto text = body.toLowerCase();
    for (const auto* phrase : { "prompt is too long", "context_length_exceeded", "context length", "context window",
                                "maximum context", "too many tokens", "exceeds the context", "request too large" })
        if (text.contains (phrase))
            return true;

    return status == 413;
}

//==============================================================================
ProviderSettings defaultsFor (const juce::String& protocol)
{
    ProviderSettings s;
    s.protocol = protocol;

    if (protocol == "anthropic")
    {
        s.baseUrl = "https://api.anthropic.com";
        s.model = "claude-opus-5-5";
        s.effort = "medium";
    }
    else
    {
        // OpenAI-compatible: the model name is the provider's (left for the user to type).
        s.protocol = "openai";
        s.baseUrl = "https://api.openai.com/v1";
    }

    return s;
}

std::unique_ptr<Http> makeHttp()    { return std::make_unique<JuceHttp>(); }

std::unique_ptr<Conversation> makeConversation (const ProviderSettings& settings, const juce::String& apiKey, const juce::String& system,
                                                const juce::var& tools, std::shared_ptr<Http> http)
{
    if (http == nullptr)
        http = makeHttp();

    if (settings.protocol == "anthropic")
        return std::make_unique<AnthropicConversation> (settings, apiKey, system, tools, std::move (http));

    return std::make_unique<OpenAiConversation> (settings, apiKey, system, tools, std::move (http));
}

//==============================================================================
void SseParser::line (const juce::String& text, const std::function<void (const juce::String&, const juce::String&)>& onEvent)
{
    if (text.isEmpty())
    {
        if (data.isNotEmpty())
            onEvent (event, data);
        event.clear();
        data.clear();
        return;
    }

    if (text.startsWithChar (':'))
        return; // a comment (keep-alive)

    const auto field = text.upToFirstOccurrenceOf (":", false, false);
    auto value = text.fromFirstOccurrenceOf (":", false, false);
    if (value.startsWithChar (' '))
        value = value.substring (1);

    if (field == "event")
        event = value;
    else if (field == "data")
        data = data.isEmpty() ? value : data + "\n" + value;
}

juce::var parseArguments (const juce::String& json, bool& valid)
{
    valid = true;
    if (json.trim().isEmpty())
        return object();

    juce::var parsed;
    if (juce::JSON::parse (json, parsed).failed() || ! parsed.isObject())
    {
        valid = false;
        return object();
    }

    return parsed;
}

//==============================================================================
void AnthropicAccumulator::apply (const juce::var& e)
{
    const auto type = e["type"].toString();
    const auto index = (int) e["index"];

    // message_start carries the input counts, message_delta the final output count (and, on some
    // models, the input counts again): take each number the latest event gives.
    const auto& u = type == "message_start" ? e["message"]["usage"] : e["usage"];
    if (u.isObject())
    {
        if (u.hasProperty ("input_tokens"))                 usage.input = (int) u["input_tokens"];
        if (u.hasProperty ("cache_read_input_tokens"))      usage.cacheRead = (int) u["cache_read_input_tokens"];
        if (u.hasProperty ("cache_creation_input_tokens"))  usage.cacheWrite = (int) u["cache_creation_input_tokens"];
        if (u.hasProperty ("output_tokens"))                usage.output = (int) u["output_tokens"];
    }

    if (type == "content_block_start")
    {
        // Kept as streamed: thinking blocks (and their signatures) go back unchanged next time.
        auto block = e["content_block"];
        if (auto* d = block.getDynamicObject())
            block = juce::var (d->clone().release());

        while (blocks.size() <= index)
        {
            blocks.add ({});
            partialJson.add ({});
        }

        blocks.set (index, block);
        partialJson.set (index, {});
        return;
    }

    if (type == "content_block_delta" && juce::isPositiveAndBelow (index, blocks.size()))
    {
        auto block = blocks[index];
        const auto& delta = e["delta"];
        const auto kind = delta["type"].toString();

        if (kind == "text_delta")
            set (block, "text", block["text"].toString() + delta["text"].toString());
        else if (kind == "thinking_delta")
            set (block, "thinking", block["thinking"].toString() + delta["thinking"].toString());
        else if (kind == "signature_delta")
            set (block, "signature", block["signature"].toString() + delta["signature"].toString());
        else if (kind == "input_json_delta")
            partialJson.set (index, partialJson[index] + delta["partial_json"].toString());
        return;
    }

    if (type == "content_block_stop" && juce::isPositiveAndBelow (index, blocks.size()))
    {
        auto block = blocks[index];
        if (block["type"].toString() == "tool_use")
        {
            auto valid = true;
            const auto input = parseArguments (partialJson[index], valid);
            set (block, "input", input);
            if (! valid)
                partialJson.set (index, "\x01invalid"); // remembered for turn()
        }
        return;
    }

    if (type == "message_delta")
    {
        if (e["delta"]["stop_reason"].isString())
            stopReason = e["delta"]["stop_reason"].toString();
        return;
    }

    if (type == "message_stop")
    {
        stopped = true;
        return;
    }

    if (type == "error")
        error = e["error"]["type"].toString() + ": " + e["error"]["message"].toString();
}

juce::var AnthropicAccumulator::message() const
{
    juce::Array<juce::var> content;
    for (const auto& b : blocks)
        if (b.isObject())
            content.add (b);

    auto m = object();
    set (m, "role", "assistant");
    set (m, "content", content);
    return m;
}

juce::String AnthropicAccumulator::text() const
{
    juce::String all;
    for (const auto& b : blocks)
        if (b["type"].toString() == "text")
            all << b["text"].toString();
    return all;
}

Turn AnthropicAccumulator::turn() const
{
    Turn t;
    t.text = text();
    t.stopReason = stopReason;
    t.usage = usage;

    for (int i = 0; i < blocks.size(); ++i)
        if (blocks[i]["type"].toString() == "tool_use")
            t.calls.push_back ({ blocks[i]["id"].toString(), blocks[i]["name"].toString(), blocks[i]["input"], partialJson[i] != "\x01invalid" });

    return t;
}

//==============================================================================
void OpenAiAccumulator::apply (const juce::var& chunk)
{
    // Sent (by providers that do) in a last chunk with no choices.
    if (const auto& u = chunk["usage"]; u.isObject())
    {
        const auto cached = (int) u["prompt_tokens_details"]["cached_tokens"];
        usage.cacheRead = cached;
        usage.input = juce::jmax (0, (int) u["prompt_tokens"] - cached);
        usage.output = (int) u["completion_tokens"];
    }

    const auto* choices = chunk["choices"].getArray();
    if (choices == nullptr || choices->isEmpty() || ! choices->getReference (0).isObject())
        return; // [0] of a var that holds none reads past its end
    const auto& choice = choices->getReference (0);

    const auto& delta = choice["delta"];
    if (delta["content"].isString())
        content << delta["content"].toString();

    if (auto* toolCalls = delta["tool_calls"].getArray())
        for (const auto& tc : *toolCalls)
        {
            const auto i = tc.hasProperty ("index") ? (int) tc["index"] : (int) calls.size();
            if (i < 0 || i > 256)
                continue;
            if ((int) calls.size() <= i)
                calls.resize ((size_t) i + 1);

            auto& call = calls[(size_t) i];
            if (tc["id"].isString() && tc["id"].toString().isNotEmpty())
                call.id = tc["id"].toString();
            if (tc["function"]["name"].isString())
                call.name << tc["function"]["name"].toString();
            if (tc["function"]["arguments"].isString())
                call.arguments << tc["function"]["arguments"].toString();
        }

    if (choice["finish_reason"].isString())
        finishReason = choice["finish_reason"].toString();
}

juce::var OpenAiAccumulator::message() const
{
    auto m = object();
    set (m, "role", "assistant");
    set (m, "content", content.isNotEmpty() ? juce::var (content) : juce::var());

    if (! calls.empty())
    {
        juce::Array<juce::var> list;
        for (const auto& c : calls)
        {
            auto function = object();
            set (function, "name", c.name);
            set (function, "arguments", c.arguments.isNotEmpty() ? c.arguments : juce::String ("{}"));

            auto call = object();
            set (call, "id", c.id);
            set (call, "type", "function");
            set (call, "function", function);
            list.add (call);
        }
        set (m, "tool_calls", list);
    }

    return m;
}

Turn OpenAiAccumulator::turn() const
{
    Turn t;
    t.text = content;
    t.stopReason = finishReason;
    t.usage = usage;

    for (const auto& c : calls)
    {
        ToolCall call { c.id, c.name, {}, true };
        call.args = parseArguments (c.arguments, call.argsValid);
        t.calls.push_back (std::move (call));
    }

    return t;
}

} // namespace label::ai
