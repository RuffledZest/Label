// The song's state as JSON text, faster than juce::JSON::toString (engine/bridge/JsonText.h):
// the same values, read back by JUCE's own parser.
#include "TestHelpers.h"
#include "bridge/JsonText.h"

namespace
{
    // Same values: numbers by value (JUCE writes 40.0 where we write 40), the rest as they are.
    bool sameValue (const juce::var& a, const juce::var& b)
    {
        const auto isNumber = [] (const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };
        if (isNumber (a) || isNumber (b))
            return isNumber (a) && isNumber (b) && (double) a == (double) b;
        if (a.isBool() || b.isBool())
            return a.isBool() && b.isBool() && (bool) a == (bool) b;
        if (a.isString() || b.isString())
            return a.isString() && b.isString() && a.toString() == b.toString();
        if (const auto* x = a.getArray())
        {
            const auto* y = b.getArray();
            if (y == nullptr || x->size() != y->size())
                return false;
            for (int i = 0; i < x->size(); ++i)
                if (! sameValue (x->getReference (i), y->getReference (i)))
                    return false;
            return true;
        }
        if (auto* x = a.getDynamicObject())
        {
            auto* y = b.getDynamicObject();
            if (y == nullptr || x->getProperties().size() != y->getProperties().size())
                return false;
            for (int i = 0; i < x->getProperties().size(); ++i)
                if (x->getProperties().getName (i) != y->getProperties().getName (i)
                    || ! sameValue (x->getProperties().getValueAt (i), y->getProperties().getValueAt (i)))
                    return false;
            return true;
        }
        return (a.isVoid() || a.isUndefined()) && (b.isVoid() || b.isUndefined());
    }

    juce::var songLike (int tracks)
    {
        juce::Array<juce::var> list;
        for (int i = 0; i < tracks; ++i)
        {
            auto* t = new juce::DynamicObject();
            t->setProperty ("id", juce::String (1000 + i));
            t->setProperty ("name", "Rock 'n' Roll \"" + juce::String (i) + "\"");
            t->setProperty ("path", "C:\\Users\\Someone\\Music\\Song.label\\audio\\take " + juce::String (i) + ".wav");
            t->setProperty ("lyric", juce::String::fromUTF8 ("さくら 🎤\nnext\ttab \x01 end"));
            t->setProperty ("volumeDb", -3.5 * i);
            t->setProperty ("pan", 0.1 * i);
            t->setProperty ("length", 40.0);
            t->setProperty ("big", (juce::int64) 1 << 40);
            t->setProperty ("muted", i % 2 == 0);
            t->setProperty ("parent", juce::var());
            juce::Array<juce::var> notes;
            for (int n = 0; n < 50; ++n)
            {
                auto* note = new juce::DynamicObject();
                note->setProperty ("pitch", 48 + n % 12);
                note->setProperty ("start", n * 0.25);
                note->setProperty ("length", 0.9);
                note->setProperty ("velocity", 90);
                notes.add (juce::var (note));
            }
            t->setProperty ("notes", notes);
            list.add (juce::var (t));
        }
        auto* song = new juce::DynamicObject();
        song->setProperty ("bpm", 120.0);
        song->setProperty ("tiny", 1.0e-7);
        song->setProperty ("huge", 3.0e12);
        song->setProperty ("tracks", list);
        song->setProperty ("empty", juce::Array<juce::var>());
        song->setProperty ("nothing", new juce::DynamicObject());
        return juce::var (song);
    }
}

TEST_CASE ("JSON text reads back as the same values JUCE's writer gives")
{
    // (Scalars inside an array: juce::JSON::parse wants an object or array at the top.)
    for (const auto& v : { songLike (0), songLike (3), songLike (60),
                           juce::var (juce::Array<juce::var> { 2.5, 0.1 * 3, 1.0 / 3.0, 1.0e-7, 3.0e12, -0.0, "just text", juce::var() }) })
    {
        const auto ours = label::json::toText (v);
        const auto juces = juce::JSON::toString (v, true);

        juce::var back;
        REQUIRE (juce::JSON::parse (ours, back).wasOk());
        // The same values JUCE's own text gives (it rounds doubles: 0.1 * 3 is written 0.3).
        CHECK (sameValue (back, juce::JSON::parse (juces)));
    }
}

TEST_CASE ("JSON text: how values are written")
{
    using label::json::toText;

    auto* o = new juce::DynamicObject();
    o->setProperty ("a", 1);
    o->setProperty ("b", juce::Array<juce::var> { true, juce::var(), "x\"y\\z" });
    o->setProperty ("c", 0.9);
    o->setProperty ("d", 40.0);
    // (Expected texts outside CHECK: MSVC's preprocessor mangles raw strings in macro arguments.)
    const juce::String object = R"({"a":1,"b":[true,null,"x\"y\\z"],"c":0.9,"d":40})";
    CHECK (toText (juce::var (o)) == object);

    const juce::String escaped = R"("line\nbreak\ttab\u0001")";
    CHECK (toText (juce::String ("line\nbreak\ttab\x01")) == escaped);
    CHECK (toText (juce::String::fromUTF8 ("さくら")) == juce::String::fromUTF8 ("\"さくら\""));
    CHECK (toText (std::numeric_limits<double>::quiet_NaN()) == "null");
    CHECK (toText (std::numeric_limits<double>::infinity()) == "null");
    CHECK (toText (-0.1) == "-0.1");
    CHECK (toText ((juce::int64) 1 << 40) == "1099511627776");
    CHECK (toText (0.1 * 3) == "0.3"); // as JUCE writes it: not 0.30000000000000004
    CHECK (toText (0.1 * 41) == juce::JSON::toString (0.1 * 41)); // 4.100000000000001
    CHECK (toText (40.0) == "40");
}

TEST_CASE ("JSON text of a big song is quicker than JUCE's")
{
    const auto song = songLike (400); // ~2 MB, like a 200-track song's state

    // The best of a few turns each: on a busy machine (CI's Macs) a single one can be held up.
    double juceMs = 1.0e9, ourMs = 1.0e9;
    int juceLength = 0, ourLength = 0;
    const auto timed = [] (double& best, int& length, auto&& f)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        const auto text = f();
        best = std::min (best, juce::Time::getMillisecondCounterHiRes() - started);
        length = text.length();
    };

    for (int turn = 0; turn < 5; ++turn)
    {
        timed (juceMs, juceLength, [&] { return juce::JSON::toString (song, true); });
        timed (ourMs, ourLength, [&] { return label::json::toText (song); });
    }

    MESSAGE ("JUCE " << juceMs << " ms, ours " << ourMs << " ms (" << ourLength << " characters, JUCE's " << juceLength << ")");
    REQUIRE (ourLength > 1'000'000);
    CHECK (ourMs < juceMs);
}

