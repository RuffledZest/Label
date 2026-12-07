// The assistant's chat kept per song (engine/ai/Chat, docs/plan-ai.md step 5 part 2): Label's own
// summary of a long chat, the files in app data, a saved history carried on exactly, and a
// request the provider finds too long recognised as such.
#include "TestHelpers.h"

#include "ai/Chat.h"
#include "ai/Provider.h"
#include "ai/Tools.h"

using namespace label;

namespace
{
    juce::var json (const juce::String& text)    { return juce::JSON::parse (text); }

    struct ScriptedHttp final : ai::Http
    {
        std::vector<std::pair<int, juce::String>> replies; // status, body (200: an SSE stream)
        std::vector<juce::var> sent;

        Response postStreaming (const juce::String&, const juce::StringPairArray&, const juce::String& body,
                                const std::function<void (const juce::String&)>& onLine, const std::atomic<bool>&) override
        {
            sent.push_back (json (body));
            REQUIRE (! replies.empty());
            const auto [status, text] = replies.front();
            replies.erase (replies.begin());
            if (status == 200)
                for (const auto& line : juce::StringArray::fromLines (text))
                    onLine (line);
            return { status, {}, status == 200 ? juce::String() : text };
        }
    };

    juce::String anthropicReply (const char* text)
    {
        juce::String s;
        for (const auto& e : { juce::String (R"({"type":"message_start","message":{"id":"m"}})"),
                               juce::String (R"({"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}})"),
                               juce::String (R"({"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":")") + text + "\"}}",
                               juce::String (R"({"type":"content_block_stop","index":0})"),
                               juce::String (R"({"type":"message_delta","delta":{"stop_reason":"end_turn"}})"),
                               juce::String (R"({"type":"message_stop"})") })
            s << "data: " << e << "\n\n";
        return s;
    }

    juce::var request (const juce::String& asked, std::initializer_list<const char*> tools, const juce::String& answer)
    {
        juce::Array<juce::var> used;
        for (const auto* t : tools)
            used.add (json (t));
        auto* a = new juce::DynamicObject();
        a->setProperty ("role", "assistant");
        a->setProperty ("text", answer);
        a->setProperty ("tools", used);
        auto* u = new juce::DynamicObject();
        u->setProperty ("role", "user");
        u->setProperty ("text", asked);
        return juce::Array<juce::var> { juce::var (u), juce::var (a) };
    }

    juce::Array<juce::var> transcriptOf (std::initializer_list<juce::var> requests)
    {
        juce::Array<juce::var> t;
        for (const auto& r : requests)
            t.addArray (*r.getArray());
        return t;
    }

    juce::File scratchFolder()
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("label-chat-test", {}, false);
        dir.createDirectory();
        return dir;
    }
}

TEST_CASE ("AI chat: Label's summary keeps what was asked and changed, skips looking, and the newest requests come first")
{
    CHECK (ai::chat::summarise ({}).isEmpty());

    const auto t = transcriptOf ({
        request ("make a bass line", { R"({"name":"get_song","args":{},"ok":true})",
                                       R"({"name":"add_track","args":{"kind":"instrument","preset":"bass"},"ok":true})",
                                       R"({"name":"set_tempo","args":{"bpm":500},"ok":false,"error":"Out of range"})" }, "Added a bass."),
        request ("now drums", {}, "I can't add drums yet.") });

    const auto s = ai::chat::summarise (t);
    CHECK (s.startsWith ("<earlier-chat>"));
    CHECK (s.endsWith ("</earlier-chat>"));
    CHECK (s.contains ("\"make a bass line\""));
    CHECK (s.contains ("add_track {\"kind\":\"instrument\",\"preset\":\"bass\"}"));
    CHECK (s.contains ("set_tempo {\"bpm\":500} (failed: Out of range)"));
    CHECK_FALSE (s.contains ("get_song"));                         // looking changed nothing
    CHECK (s.contains ("You said: \"Added a bass.\""));
    CHECK (s.indexOf ("make a bass line") < s.indexOf ("now drums")); // oldest first

    // A long chat: the newest requests stay in full, older ones are shortened, then left out.
    juce::Array<juce::var> longChat;
    for (int i = 0; i < 200; ++i)
        longChat.addArray (*request ("request number " + juce::String (i) + " " + juce::String::repeatedString ("x", 100),
                                     { R"({"name":"edit_notes","args":{"clip_id":"c1","add":[{"pitch":60}]},"ok":true})" },
                                     juce::String::repeatedString ("y", 300)).getArray());
    const auto shortened = ai::chat::summarise (longChat, 6000);
    CHECK (shortened.length() < 6600);
    CHECK (shortened.contains ("request number 199"));
    CHECK (shortened.contains ("earlier requests are left out"));
    CHECK_FALSE (shortened.contains ("request number 0 "));
    CHECK (shortened.fromFirstOccurrenceOf ("request number 199", false, false).contains ("edit_notes"));
}

TEST_CASE ("AI chat: a song's chat is kept in its own file, read back only for that song, and an empty chat removes it")
{
    const auto dir = scratchFolder();
    const auto song = dir.getChildFile ("My Song.label");
    const auto other = dir.getChildFile ("Other.label");
    const auto file = ai::chat::fileFor (dir.getChildFile ("Chats"), song);

    CHECK (file != ai::chat::fileFor (dir.getChildFile ("Chats"), other));
    CHECK (ai::chat::read (file, song).isVoid());

    auto* c = new juce::DynamicObject();
    c->setProperty ("provider", "anthropic|https://api.anthropic.com|claude-opus-5-5");
    c->setProperty ("history", json (R"([{"role":"user","content":"hi"},{"role":"assistant","content":[{"type":"thinking","thinking":"t","signature":"s"}]}])"));
    c->setProperty ("transcript", transcriptOf ({ request ("hi", {}, "Hello.") }));
    REQUIRE (ai::chat::write (file, song, juce::var (c)));

    const auto back = ai::chat::read (file, song);
    CHECK (back["provider"].toString() == "anthropic|https://api.anthropic.com|claude-opus-5-5");
    CHECK (back["history"][1]["content"][0]["signature"].toString() == "s"); // exactly as sent
    CHECK (back["transcript"][1]["text"].toString() == "Hello.");
   #if JUCE_WINDOWS
    CHECK (ai::chat::read (file, juce::File (song.getFullPathName().toUpperCase()))["transcript"].size() == 2);
   #endif

    // Another song's file never shows up as this song's chat.
    const auto otherFile = ai::chat::fileFor (dir.getChildFile ("Chats"), other);
    REQUIRE (file.copyFileTo (otherFile));
    CHECK (ai::chat::read (otherFile, other).isVoid());

    auto* empty = new juce::DynamicObject();
    empty->setProperty ("transcript", juce::Array<juce::var>());
    CHECK (ai::chat::write (file, song, juce::var (empty)));
    CHECK_FALSE (file.exists());

    dir.deleteRecursively();
}

TEST_CASE ("AI chat: a saved history goes back to the same AI unchanged; the budget and too-long errors")
{
    std::atomic<bool> cancel { false };
    const auto saved = json (R"([{"role":"user","content":"hi"},
        {"role":"assistant","content":[{"type":"thinking","thinking":"t","signature":"sig"},{"type":"text","text":"Hello."}]}])");

    {
        auto http = std::make_shared<ScriptedHttp>();
        http->replies.push_back ({ 200, anthropicReply ("Again.") });
        auto c = ai::makeConversation (ai::defaultsFor ("anthropic"), "k", "s", ai::describeTools(), http);
        c->restore (saved);
        c->addUserText ("more");
        CHECK (c->next ({}, cancel).text == "Again.");
        const auto& messages = http->sent[0]["messages"];
        REQUIRE (messages.size() == 3);
        CHECK (messages[1]["content"][0]["signature"].toString() == "sig");
        CHECK (messages[2]["content"].toString() == "more");
    }

    {
        // OpenAI-compatible: today's instructions replace the saved ones.
        auto http = std::make_shared<ScriptedHttp>();
        http->replies.push_back ({ 200, "data: {\"choices\":[{\"index\":0,\"delta\":{\"content\":\"Ok\"},\"finish_reason\":\"stop\"}]}\n\ndata: [DONE]\n\n" });
        auto settings = ai::defaultsFor ("openai");
        settings.model = "m";
        auto c = ai::makeConversation (settings, "k", "today", ai::describeTools(), http);
        c->restore (json (R"([{"role":"system","content":"old"},{"role":"user","content":"hi"},{"role":"assistant","content":"Hello."}])"));
        c->addUserText ("more");
        CHECK (c->next ({}, cancel).text == "Ok");
        const auto& messages = http->sent[0]["messages"];
        REQUIRE (messages.size() == 4);
        CHECK (messages[0]["content"].toString() == "today");
        CHECK (messages[1]["content"].toString() == "hi");
    }

    {
        // "Too long" is told apart from other failures, so Label can start afresh from a summary.
        auto http = std::make_shared<ScriptedHttp>();
        http->replies.push_back ({ 400, R"({"type":"error","error":{"type":"invalid_request_error","message":"prompt is too long: 210000 tokens > 200000 maximum"}})" });
        http->replies.push_back ({ 400, R"({"type":"error","error":{"type":"invalid_request_error","message":"max_tokens: must be at most 64000"}})" });
        auto c = ai::makeConversation (ai::defaultsFor ("anthropic"), "k", "s", ai::describeTools(), http);
        c->addUserText ("x");
        const auto tooLong = c->next ({}, cancel);
        CHECK (tooLong.tooLong);
        CHECK (tooLong.error.contains ("prompt is too long"));
        CHECK_FALSE (c->next ({}, cancel).tooLong);
    }

    CHECK (ai::saysTooLong (400, R"({"error":{"code":"context_length_exceeded","message":"This model's maximum context length is 128000 tokens"}})"));
    CHECK (ai::saysTooLong (413, "Request Entity Too Large"));
    CHECK_FALSE (ai::saysTooLong (401, "prompt is too long"));
    CHECK_FALSE (ai::saysTooLong (400, R"({"error":{"message":"Unknown model"}})"));

    auto local = ai::defaultsFor ("openai");
    local.baseUrl = "http://localhost:11434/v1";
    CHECK (ai::chat::tokenBudget (local) < ai::chat::tokenBudget (ai::defaultsFor ("openai")));
    CHECK (ai::chat::tokenBudget (ai::defaultsFor ("anthropic")) >= 100000);
    const auto bigHistory = json ("[{\"role\":\"user\",\"content\":\"" + juce::String::repeatedString ("a", 4000) + "\"}]");
    CHECK (ai::chat::estimateTokens (bigHistory) >= 1000);
    CHECK (ai::chat::providerKey (local) == "openai|http://localhost:11434/v1|" + local.model);
}
