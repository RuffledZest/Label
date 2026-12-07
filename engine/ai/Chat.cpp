#include "ai/Chat.h"

namespace label::ai::chat
{

namespace
{
    juce::String songPath (const juce::File& bundle)
    {
        auto path = bundle.getFullPathName();
       #if JUCE_WINDOWS
        path = path.toLowerCase(); // one song, however its path was typed
       #endif
        return path;
    }

    juce::String clipped (const juce::String& text, int maxChars)
    {
        const auto t = text.trim();
        return t.length() <= maxChars ? t : t.substring (0, maxChars).trimEnd() + "...";
    }

    juce::String compact (const juce::var& v)
    {
        return juce::JSON::toString (v, juce::JSON::FormatOptions{}.withSpacing (juce::JSON::Spacing::none));
    }

    bool readsOnly (const juce::String& tool)
    {
        return tool == "get_song" || tool == "get_notes" || tool == "get_effect" || tool == "analyze_clip";
    }

    /** One request (the user's words and what came of it), in full or shortened. */
    juce::String describe (const juce::var& user, const juce::var& assistant, bool full)
    {
        juce::String s;
        s << "- The user asked: \"" << clipped (user["text"].toString(), full ? 600 : 160) << "\"\n";

        if (! full || ! assistant.isObject())
            return s;

        juce::StringArray done;
        auto more = 0;
        if (auto* tools = assistant["tools"].getArray())
            for (const auto& t : *tools)
            {
                const auto name = t["name"].toString();
                if (readsOnly (name) && (bool) t["ok"])
                    continue;
                if (done.size() >= 20)
                {
                    ++more;
                    continue;
                }
                auto line = name + " " + clipped (compact (t["args"]), 200);
                if (! (bool) t["ok"])
                    line << " (failed: " << clipped (t["error"].toString(), 120) << ")";
                done.add (line);
            }

        if (! done.isEmpty())
            s << "  Done: " << done.joinIntoString ("; ") << (more > 0 ? "; and " + juce::String (more) + " more" : juce::String()) << "\n";

        if (const auto answer = assistant["text"].toString(); answer.isNotEmpty())
            s << "  You said: \"" << clipped (answer, 500) << "\"\n";
        if ((bool) assistant["stopped"])
            s << "  (The user stopped it.)\n";
        if (const auto error = assistant["error"].toString(); error.isNotEmpty())
            s << "  (It ended with an error: " << clipped (error, 160) << ")\n";

        return s;
    }

    bool isLocal (const juce::String& url)
    {
        const auto host = juce::URL (url).getDomain().toLowerCase();
        return host == "localhost" || host == "127.0.0.1" || host == "[::1]" || host == "::1" || host.endsWith (".local");
    }
}

juce::String providerKey (const ProviderSettings& s)
{
    auto url = s.baseUrl.trim();
    while (url.endsWithChar ('/'))
        url = url.dropLastCharacters (1);
    return s.protocol + "|" + url + "|" + s.model.trim();
}

int estimateTokens (const juce::var& history)
{
    return juce::JSON::toString (history, true).length() / 4;
}

int tokenBudget (const ProviderSettings& s)
{
    if (s.protocol == "anthropic")
        return 150000;  // every current Claude model reads 200k or more
    if (isLocal (s.baseUrl))
        return 12000;   // local models often run with a small window; the tools alone take some
    return 100000;
}

juce::String summarise (const juce::Array<juce::var>& transcript, int maxChars)
{
    // The requests, as (user, assistant) pairs; notes are Label's own and left out.
    std::vector<std::pair<juce::var, juce::var>> requests;
    for (int i = 0; i < transcript.size(); ++i)
        if (transcript[i]["role"].toString() == "user")
        {
            const auto next = i + 1 < transcript.size() && transcript[i + 1]["role"].toString() == "assistant" ? transcript[i + 1] : juce::var();
            requests.emplace_back (transcript[i], next);
        }

    if (requests.empty())
        return {};

    // Newest first, in full while there's room, then shortened, then left out.
    juce::StringArray parts;
    auto used = 0, leftOut = 0;
    for (auto i = (int) requests.size() - 1; i >= 0; --i)
    {
        auto part = describe (requests[(size_t) i].first, requests[(size_t) i].second, true);
        if (used + part.length() > maxChars)
            part = describe (requests[(size_t) i].first, requests[(size_t) i].second, false);
        if (used + part.length() > maxChars)
        {
            leftOut = i + 1;
            break;
        }
        used += part.length();
        parts.insert (0, part);
    }

    juce::String s;
    s << "<earlier-chat>\n"
      << "This chat started earlier. So that it fits, Label gives you its own summary of the earlier requests (oldest first) "
         "instead of the whole conversation. The song as it is now is in <song>: trust that over the summary.\n";
    if (leftOut > 0)
        s << "(" << leftOut << " earlier request" << (leftOut == 1 ? " is" : "s are") << " left out.)\n";
    s << parts.joinIntoString ("") << "</earlier-chat>";
    return s;
}

juce::File fileFor (const juce::File& chatsFolder, const juce::File& songBundle)
{
    return chatsFolder.getChildFile (juce::String::toHexString (songPath (songBundle).hashCode64()) + ".json");
}

juce::var read (const juce::File& chatFile, const juce::File& songBundle)
{
    if (! chatFile.existsAsFile())
        return {};

    const auto chat = juce::JSON::parse (chatFile.loadFileAsString());
    if (chat["format"].toString() != "label-chat" || (int) chat["version"] > fileVersion
        || chat["song"].toString() != songPath (songBundle) || ! chat["transcript"].isArray())
        return {};

    return chat;
}

bool write (const juce::File& chatFile, const juce::File& songBundle, const juce::var& chat)
{
    const auto* transcript = chat["transcript"].getArray();
    if (transcript == nullptr || transcript->isEmpty())
        return ! chatFile.exists() || chatFile.deleteFile();

    auto* o = new juce::DynamicObject();
    o->setProperty ("format", "label-chat");
    o->setProperty ("version", fileVersion);
    o->setProperty ("song", songPath (songBundle));
    o->setProperty ("provider", chat["provider"]);
    o->setProperty ("history", chat["history"]);
    o->setProperty ("transcript", chat["transcript"]);

    if (! chatFile.getParentDirectory().createDirectory())
        return false;

    juce::TemporaryFile temp (chatFile);
    return temp.getFile().replaceWithText (juce::JSON::toString (juce::var (o), true)) && temp.overwriteTargetFileWithTemporary();
}

} // namespace label::ai::chat
