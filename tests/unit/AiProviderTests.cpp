// The AI assistant's providers (engine/ai/Provider, Keys; docs/plan-ai.md step 2): streams parsed
// as the providers send them (recorded here, no network), the requests Label sends, history kept
// exactly as streamed (Anthropic's thinking blocks go back unchanged), retries, errors in words,
// and keys in the system's credential store.
#include "TestHelpers.h"

#include "ai/Keys.h"
#include "ai/Provider.h"
#include "ai/Tools.h"

using namespace label;

namespace
{
    juce::var json (const juce::String& text)    { return juce::JSON::parse (text); }

    struct FakeHttp final : ai::Http
    {
        struct Scripted
        {
            int status = 200;
            juce::StringArray lines;
            juce::String body;
        };

        std::vector<Scripted> replies;
        struct Sent { juce::String url; juce::StringPairArray headers; juce::var body; };
        std::vector<Sent> sent;

        Response postStreaming (const juce::String& url, const juce::StringPairArray& headers, const juce::String& body,
                                const std::function<void (const juce::String&)>& onLine, const std::atomic<bool>&) override
        {
            sent.push_back ({ url, headers, json (body) });
            REQUIRE (! replies.empty());
            const auto reply = replies.front();
            replies.erase (replies.begin());

            if (reply.status == 200)
                for (const auto& l : reply.lines)
                    onLine (l);

            return { reply.status, {}, reply.body };
        }
    };

    /** An SSE stream: one "data:" event per JSON line (with its event name for Anthropic). */
    juce::StringArray events (std::initializer_list<const char*> jsonLines, bool named = true)
    {
        juce::StringArray lines;
        for (const auto* j : jsonLines)
        {
            const auto parsed = json (j);
            if (named && parsed["type"].isString())
                lines.add ("event: " + parsed["type"].toString());
            lines.add (juce::String ("data: ") + juce::String::fromUTF8 (j));
            lines.add ({});
        }
        return lines;
    }

    juce::StringArray anthropicToolTurn()
    {
        return events ({
            R"({"type":"message_start","message":{"id":"msg_1","type":"message","role":"assistant","content":[],"usage":{"input_tokens":12,"cache_read_input_tokens":3000,"cache_creation_input_tokens":200,"output_tokens":1}}})",
            R"({"type":"content_block_start","index":0,"content_block":{"type":"thinking","thinking":"","signature":""}})",
            R"({"type":"content_block_delta","index":0,"delta":{"type":"thinking_delta","thinking":"A bass line"}})",
            R"({"type":"content_block_delta","index":0,"delta":{"type":"signature_delta","signature":"sig-abc"}})",
            R"({"type":"content_block_stop","index":0})",
            R"({"type":"ping"})",
            R"({"type":"content_block_start","index":1,"content_block":{"type":"text","text":""}})",
            R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"Adding "}})",
            R"({"type":"content_block_delta","index":1,"delta":{"type":"text_delta","text":"a bass track."}})",
            R"({"type":"content_block_stop","index":1})",
            R"({"type":"content_block_start","index":2,"content_block":{"type":"tool_use","id":"toolu_1","name":"add_track","input":{}}})",
            R"({"type":"content_block_delta","index":2,"delta":{"type":"input_json_delta","partial_json":"{\"kind\": \"instr"}})",
            R"({"type":"content_block_delta","index":2,"delta":{"type":"input_json_delta","partial_json":"ument\", \"preset\": \"bass\"}"}})",
            R"({"type":"content_block_stop","index":2})",
            R"({"type":"message_delta","delta":{"stop_reason":"tool_use"},"usage":{"output_tokens":40}})",
            R"({"type":"message_stop"})" });
    }

    juce::StringArray anthropicEndTurn (const char* text)
    {
        const auto delta = juce::String (R"({"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":")") + text + "\"}}";
        return events ({
            R"({"type":"message_start","message":{"id":"msg_2"}})",
            R"({"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}})",
            delta.toRawUTF8(),
            R"({"type":"content_block_stop","index":0})",
            R"({"type":"message_delta","delta":{"stop_reason":"end_turn"}})",
            R"({"type":"message_stop"})" });
    }

    ai::ProviderSettings anthropic()    { return ai::defaultsFor ("anthropic"); }
}

TEST_CASE ("AI providers: Server-Sent Events are split into events, multi-line data and comments included")
{
    ai::SseParser parser;
    std::vector<std::pair<juce::String, juce::String>> got;
    const auto on = [&] (const juce::String& e, const juce::String& d) { got.push_back ({ e, d }); };

    for (const auto* l : { ": keep-alive", "event: message_start", "data: {\"a\":", "data: 1}", "", "data:[DONE]", "" })
        parser.line (l, on);

    REQUIRE (got.size() == 2);
    CHECK (got[0].first == "message_start");
    CHECK (got[0].second == "{\"a\":\n1}");
    CHECK (got[1].first.isEmpty());
    CHECK (got[1].second == "[DONE]");
}

TEST_CASE ("AI providers: an Anthropic turn streams text, thinking and a tool call, and its history goes back unchanged")
{
    auto http = std::make_shared<FakeHttp>();
    http->replies.push_back ({ 200, anthropicToolTurn() });
    http->replies.push_back ({ 200, anthropicEndTurn ("Done.") });

    auto chat = ai::makeConversation (anthropic(), "sk-test", "You help in Label.", ai::describeTools(), http);
    chat->addUserText ("make a bass line");

    std::atomic<bool> cancel { false };
    juce::StringArray seen;
    const auto turn = chat->next ([&] (const juce::String& t) { seen.addIfNotAlreadyThere (t); }, cancel);

    CHECK (turn.error.isEmpty());
    CHECK (turn.text == "Adding a bass track.");
    CHECK (seen.contains ("Adding "));               // streamed as it came
    CHECK (turn.stopReason == "tool_use");
    REQUIRE (turn.calls.size() == 1);
    CHECK (turn.calls[0].id == "toolu_1");
    CHECK (turn.calls[0].name == "add_track");
    CHECK (turn.calls[0].argsValid);
    CHECK (turn.calls[0].args["preset"].toString() == "bass");
    CHECK (turn.wantsTools());
    // What it cost: input counts from message_start, the final output count from message_delta.
    CHECK (turn.usage.input == 12);
    CHECK (turn.usage.cacheRead == 3000);
    CHECK (turn.usage.cacheWrite == 200);
    CHECK (turn.usage.output == 40);

    // The request: Anthropic's endpoint, version, key; our tools with streamed arguments; effort.
    const auto& first = http->sent[0];
    CHECK (first.url == "https://api.anthropic.com/v1/messages");
    CHECK (first.headers["anthropic-version"] == "2026-10-21");
    CHECK (first.headers["x-api-key"] == "sk-test");
    CHECK (first.body["model"].toString() == "claude-opus-5-5");
    CHECK ((bool) first.body["stream"]);
    CHECK (first.body["system"][0]["text"].toString() == "You help in Label.");
    CHECK (first.body["system"][0]["cache_control"]["type"].toString() == "ephemeral");   // shared by every chat
    CHECK (first.body["output_config"]["effort"].toString() == "medium");
    CHECK ((bool) first.body["tools"][0]["eager_input_streaming"]);
    CHECK (first.body["tools"][0]["input_schema"]["type"].toString() == "object");
    CHECK (first.body["fallbacks"].toString() == "default");
    CHECK (first.body["cache_control"]["type"].toString() == "ephemeral");   // tools and instructions cached
    CHECK (first.headers["anthropic-beta"] == "server-side-fallback-2026-07-01");
    CHECK_FALSE (first.body.hasProperty ("temperature"));

    chat->addToolResults ({ { "toolu_1", json (R"({ "ok": true, "track_id": "t1" })"), false } });
    const auto second = chat->next ({}, cancel);
    CHECK (second.text == "Done.");
    CHECK_FALSE (second.wantsTools());

    // Sent back: the assistant's blocks exactly as streamed (thinking + signature), then the result.
    const auto& messages = http->sent[1].body["messages"];
    REQUIRE (messages.size() == 3);
    const auto& assistant = messages[1];
    CHECK (assistant["role"].toString() == "assistant");
    CHECK (assistant["content"][0]["type"].toString() == "thinking");
    CHECK (assistant["content"][0]["thinking"].toString() == "A bass line");
    CHECK (assistant["content"][0]["signature"].toString() == "sig-abc");
    CHECK (assistant["content"][2]["input"]["kind"].toString() == "instrument");
    const auto& result = messages[2]["content"][0];
    CHECK (result["type"].toString() == "tool_result");
    CHECK (result["tool_use_id"].toString() == "toolu_1");
    CHECK (json (result["content"].toString())["track_id"].toString() == "t1");
    CHECK_FALSE (result.hasProperty ("is_error"));
}

TEST_CASE ("AI providers: an overloaded provider is tried again; refusals, cut-off streams and bad keys come back in words")
{
    std::atomic<bool> cancel { false };

    {
        auto http = std::make_shared<FakeHttp>();
        http->replies.push_back ({ 529, {}, R"({"type":"error","error":{"type":"overloaded_error","message":"Overloaded"}})" });
        http->replies.push_back ({ 200, anthropicEndTurn ("Hi.") });
        auto chat = ai::makeConversation (anthropic(), "k", "s", ai::describeTools(), http);
        chat->addUserText ("hello");
        const auto turn = chat->next ({}, cancel);
        CHECK (turn.error.isEmpty());
        CHECK (turn.text == "Hi.");
        CHECK (http->sent.size() == 2);
    }

    {
        auto http = std::make_shared<FakeHttp>();
        http->replies.push_back ({ 401, {}, R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})" });
        auto chat = ai::makeConversation (anthropic(), "bad", "s", ai::describeTools(), http);
        chat->addUserText ("hello");
        const auto turn = chat->next ({}, cancel);
        CHECK (turn.error.contains ("refused the key"));
        CHECK (http->sent.size() == 1);   // a bad key isn't tried again
        CHECK (chat->history().size() == 1);
    }

    {
        // Cut off before message_stop: an error, and nothing half-done goes into the history.
        auto lines = anthropicToolTurn();
        lines.removeRange (lines.size() - 6, 6);
        auto http = std::make_shared<FakeHttp>();
        http->replies.push_back ({ 200, lines });
        auto chat = ai::makeConversation (anthropic(), "k", "s", ai::describeTools(), http);
        chat->addUserText ("hello");
        CHECK (chat->next ({}, cancel).error.contains ("cut off"));
        CHECK (chat->history().size() == 1);
    }

    {
        // Garbled arguments, and a refusal: no tools are run for either.
        auto http = std::make_shared<FakeHttp>();
        http->replies.push_back ({ 200, events ({
            R"({"type":"content_block_start","index":0,"content_block":{"type":"tool_use","id":"t","name":"set_tempo","input":{}}})",
            R"({"type":"content_block_delta","index":0,"delta":{"type":"input_json_delta","partial_json":"{\"bpm\": 9"}})",
            R"({"type":"content_block_stop","index":0})",
            R"({"type":"message_delta","delta":{"stop_reason":"max_tokens"}})",
            R"({"type":"message_stop"})" }) });
        auto chat = ai::makeConversation (anthropic(), "k", "s", ai::describeTools(), http);
        chat->addUserText ("hello");
        const auto turn = chat->next ({}, cancel);
        REQUIRE (turn.calls.size() == 1);
        CHECK_FALSE (turn.calls[0].argsValid);
        CHECK_FALSE (turn.wantsTools());   // cut off by max_tokens
    }
}

TEST_CASE ("AI providers: an OpenAI-compatible turn joins streamed tool calls by index, and results go back as tool messages")
{
    auto settings = ai::defaultsFor ("openai");
    settings.baseUrl = "http://localhost:11434/v1/";
    settings.model = "qwen3";

    auto http = std::make_shared<FakeHttp>();
    http->replies.push_back ({ 200, events ({
        R"({"choices":[{"index":0,"delta":{"role":"assistant","content":"Sure, "}}]})",
        R"({"choices":[{"index":0,"delta":{"content":"one moment."}}]})",
        R"({"choices":[{"index":0,"delta":{"tool_calls":[{"index":0,"id":"call_a","type":"function","function":{"name":"set_tempo","arguments":"{\"bp"}}]}}]})",
        R"({"choices":[{"index":0,"delta":{"tool_calls":[{"index":1,"id":"call_b","type":"function","function":{"name":"get_song","arguments":""}}]}}]})",
        R"({"choices":[{"index":0,"delta":{"tool_calls":[{"index":0,"function":{"arguments":"m\": 90}"}}]}}]})",
        R"({"choices":[{"index":0,"delta":{},"finish_reason":"tool_calls"}]})",
        R"({"choices":[],"usage":{"prompt_tokens":120,"completion_tokens":8}})", // what it used, with no choices
        R"({"id":"x"})" }, false) });
    http->replies.back().lines.addArray ({ "data: [DONE]", "" });
    http->replies.push_back ({ 200, juce::StringArray { "data: {\"choices\":[{\"delta\":{\"content\":\"Set.\"},\"finish_reason\":\"stop\"}]}", "", "data: [DONE]", "" } });

    auto chat = ai::makeConversation (settings, {}, "You help in Label.", ai::describeTools(), http);
    chat->addUserText ("90 bpm please");
    std::atomic<bool> cancel { false };
    const auto turn = chat->next ({}, cancel);

    CHECK (turn.error.isEmpty());
    CHECK (turn.text == "Sure, one moment.");
    REQUIRE (turn.calls.size() == 2);
    CHECK (turn.calls[0].name == "set_tempo");
    CHECK ((int) turn.calls[0].args["bpm"] == 90);
    CHECK (turn.calls[1].name == "get_song");
    CHECK (turn.calls[1].argsValid);     // no arguments: {}
    CHECK (turn.wantsTools());
    CHECK (turn.usage.input == 120);
    CHECK (turn.usage.output == 8);

    const auto& first = http->sent[0];
    CHECK (first.url == "http://localhost:11434/v1/chat/completions");
    CHECK_FALSE (first.headers.containsKey ("Authorization"));    // a local model: no key
    CHECK (first.body["messages"][0]["role"].toString() == "system");
    CHECK (first.body["tools"][0]["type"].toString() == "function");
    CHECK (first.body["tools"][0]["function"]["parameters"]["type"].toString() == "object");

    chat->addToolResults ({ { "call_a", json (R"({ "ok": true })"), false }, { "call_b", json (R"({ "ok": false, "error": "x" })"), true } });
    CHECK (chat->next ({}, cancel).text == "Set.");

    const auto& messages = http->sent[1].body["messages"];
    REQUIRE (messages.size() == 5);
    CHECK (messages[2]["tool_calls"][0]["function"]["arguments"].toString() == "{\"bpm\": 90}");
    CHECK (messages[2]["tool_calls"][1]["function"]["arguments"].toString() == "{}");
    CHECK (messages[3]["role"].toString() == "tool");
    CHECK (messages[3]["tool_call_id"].toString() == "call_a");
    CHECK (messages[4]["tool_call_id"].toString() == "call_b");

    // With a key, it goes as a bearer token.
    auto keyed = std::make_shared<FakeHttp>();
    keyed->replies.push_back ({ 200, juce::StringArray { "data: {\"choices\":[{\"delta\":{\"content\":\"Hi\"},\"finish_reason\":\"stop\"}]}", "" } });
    auto withKey = ai::makeConversation (settings, "sk-o", "s", ai::describeTools(), keyed);
    withKey->addUserText ("hi");
    CHECK (withKey->next ({}, cancel).text == "Hi");
    CHECK (keyed->sent[0].headers["Authorization"] == "Bearer sk-o");
}

TEST_CASE ("AI keys: a key is stored, read back and forgotten in the system's credential store")
{
    const auto provider = "label-unit-test@" + juce::Uuid().toString();
    const auto key = juce::String::fromUTF8 ("sk-ant-test-ключ-🎵"); // not only ASCII
    CHECK (ai::keys::read (provider).isEmpty());
    CHECK (ai::keys::store (provider, key).isEmpty());
    CHECK (ai::keys::read (provider) == key);
    CHECK (ai::keys::store (provider, "replaced").isEmpty());
    CHECK (ai::keys::read (provider) == "replaced");
    ai::keys::forget (provider);
    CHECK (ai::keys::read (provider).isEmpty());
   #if JUCE_WINDOWS || JUCE_MAC
    CHECK (ai::keys::persistent());
   #endif
}
