// Sung phrases kept on disk (daw/SungPhrases): what a slow voice sang is there when the song opens again.
#include "TestHelpers.h"
#include "daw/SungPhrases.h"
#include "vocal/core/VocalRenderer.h"

namespace label::test
{

namespace
{
    using vocal::RenderQuality;

    vocal::SungStore::Sung sungAt (float level, RenderQuality quality = RenderQuality::draft, int samples = 1000)
    {
        vocal::SungStore::Sung s;
        s.quality = quality;
        s.phrase.start = -0.25;
        s.phrase.audio.setSize (1, samples);
        juce::FloatVectorOperations::fill (s.phrase.audio.getWritePointer (0), level, samples);
        s.phrase.basePitch = { 60.0f, 61.0f };
        s.phrase.pitch = { 60.5f, 61.5f };
        s.phrase.phonemes.push_back ({ 1, juce::String::fromUTF8 ("\xe3\x81\x95"), 0.1, 0.02, 0 });
        s.missing.add (juce::String::fromUTF8 ("\xe3\x82\x93?"));
        return s;
    }

    juce::Array<juce::File> filesIn (const juce::File& folder)    { return folder.findChildFiles (juce::File::findFiles, true); }

    /** Sings at once, and counts: 0.5 in full, 0.1 in draft. */
    class KeptSinger final : public vocal::PhraseSinger
    {
    public:
        explicit KeptSinger (juce::String files) : made (std::move (files)) {}
        mutable std::atomic<int> sung { 0 };
        bool fails = false;

        juce::String identity() const override    { return "kept"; }
        juce::String madeFrom() const override    { return made; }

        vocal::RenderedPhrase sing (const vocal::Phrase& phrase, const vocal::Expression&, RenderQuality quality,
                                    juce::StringArray& missing, juce::String& error, const std::atomic<bool>*) const override
        {
            ++sung;
            if (fails)
            {
                error = "no";
                return {};
            }
            auto s = sungAt (quality == RenderQuality::full ? 0.5f : 0.1f, quality, (int) ((phrase.back().end - phrase.front().start) * vocal::voiceSampleRate));
            missing = s.missing;
            s.phrase.start = phrase.front().start;
            s.phrase.phonemes[0].begin = phrase.front().start + 0.1;
            return s.phrase;
        }

    private:
        const juce::String made;
    };

    float levelAt (vocal::TrackRenderer& r, double from, double to)
    {
        juce::AudioBuffer<float> out (1, (int) ((to - from) * 44100.0));
        out.clear();
        r.render (from, 44100.0, out, 0, out.getNumSamples());
        return out.getRMSLevel (0, 0, out.getNumSamples());
    }
}

TEST_CASE ("sung phrases on disk: come back as they were, at the quality asked for or better")
{
    TempFolder temp;
    const auto folder = temp.dir.getChildFile ("Sung");
    SungPhrases store (folder);
    CHECK_FALSE (store.find ("a", RenderQuality::draft).has_value());
    CHECK_FALSE (folder.exists()); // asking makes nothing

    const auto one = sungAt (0.3f);
    store.keep ("a", one);

    SungPhrases later (folder); // the next run
    CHECK_FALSE (later.find ("b", RenderQuality::draft).has_value());
    CHECK_FALSE (later.find ("a", RenderQuality::full).has_value());
    const auto back = later.find ("a", RenderQuality::draft);
    REQUIRE (back.has_value());
    REQUIRE (back->phrase.audio.getNumSamples() == 1000);
    CHECK (back->phrase.audio.getSample (0, 999) == 0.3f);
    CHECK (back->phrase.start == -0.25);
    CHECK (back->phrase.basePitch == one.phrase.basePitch);
    CHECK (back->phrase.pitch == one.phrase.pitch);
    REQUIRE (back->phrase.phonemes.size() == 1);
    CHECK (back->phrase.phonemes[0].alias == one.phrase.phonemes[0].alias);
    CHECK (back->phrase.phonemes[0].note == 1);
    CHECK (back->phrase.phonemes[0].begin == 0.1);
    CHECK (back->phrase.phonemes[0].overlap == 0.02);
    CHECK (back->phrase.phonemes[0].word == 0);
    CHECK (back->missing == one.missing);

    // Sung in full, it takes the draft's place and serves both.
    later.keep ("a", sungAt (0.6f, RenderQuality::full));
    CHECK (filesIn (folder).size() == 1);
    REQUIRE (later.find ("a", RenderQuality::draft).has_value());
    CHECK (later.find ("a", RenderQuality::draft)->quality == RenderQuality::full);
}

TEST_CASE ("sung phrases on disk: a damaged file is sung again, never played")
{
    TempFolder temp;
    SungPhrases store (temp.dir);
    store.keep ("a", sungAt (0.3f));
    REQUIRE (filesIn (temp.dir).size() == 1);
    const auto file = filesIn (temp.dir)[0];
    juce::MemoryBlock good;
    REQUIRE (file.loadFileAsData (good));

    // Cut off anywhere.
    for (size_t size = 0; size < good.getSize(); size += size < 200 ? 1 : 97)
    {
        REQUIRE (file.replaceWithData (good.getData(), size));
        CHECK_FALSE (store.find ("a", RenderQuality::draft).has_value());
    }

    // Not a number where a sample should be; and any byte wrong must at least not crash.
    const auto floats = good;
    auto bad = good;
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy (static_cast<char*> (bad.getData()) + bad.getSize() / 2 / 4 * 4, &nan, 4);
    std::memcpy (static_cast<char*> (bad.getData()) + bad.getSize() / 2 / 4 * 4 + 4, &nan, 4);
    REQUIRE (file.replaceWithData (bad.getData(), bad.getSize()));
    CHECK_FALSE (store.find ("a", RenderQuality::draft).has_value());

    for (size_t at = 0; at < 80; ++at)
    {
        auto turned = good;
        static_cast<unsigned char*> (turned.getData())[at] ^= 0xff;
        REQUIRE (file.replaceWithData (turned.getData(), turned.getSize()));
        (void) store.find ("a", RenderQuality::draft);
    }

    REQUIRE (file.replaceWithData (floats.getData(), floats.getSize()));
    CHECK (store.find ("a", RenderQuality::draft).has_value());
}

TEST_CASE ("sung phrases on disk: past the limit, those not used for longest go")
{
    TempFolder temp;
    SungPhrases store (temp.dir, 50000); // about twelve of them, at some 4 kB each
    for (int i = 0; i < 8; ++i)
        store.keep ("phrase " + std::to_string (i), sungAt (0.3f));
    REQUIRE (filesIn (temp.dir).size() == 8);

    // All from long ago, but one is played now.
    for (const auto& f : filesIn (temp.dir))
        REQUIRE (f.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (30)));
    REQUIRE (store.find ("phrase 3", RenderQuality::draft).has_value());

    for (int i = 8; i < 16; ++i)
        store.keep ("phrase " + std::to_string (i), sungAt (0.3f));

    juce::int64 size = 0;
    for (const auto& f : filesIn (temp.dir))
        size += f.getSize();
    CHECK (size <= 50000);
    CHECK (store.find ("phrase 3", RenderQuality::draft).has_value());
    CHECK (store.find ("phrase 15", RenderQuality::draft).has_value());
}

TEST_CASE ("sung phrases on disk: discarded, they go and none come after")
{
    TempFolder temp;
    SungPhrases store (temp.dir);
    store.keep ("one", sungAt (0.3f));
    store.keep ("two", sungAt (0.3f));
    CHECK (store.size() > 0);

    store.discard();
    CHECK (filesIn (temp.dir).isEmpty());
    store.keep ("three", sungAt (0.3f)); // one that was still being sung
    CHECK (store.size() == 0);
    CHECK_FALSE (store.find ("one", RenderQuality::draft).has_value());
}

TEST_CASE ("sung phrases on disk: a song opens with what its voice sang before, until the voice changes")
{
    TempFolder temp;
    juce::SharedResourcePointer<vocal::VocalEngine> engine;
    engine->setSungStore (std::make_shared<SungPhrases> (temp.dir));
    const juce::ScopeGuard unset { [&] { engine->setSungStore (nullptr); } };
    const auto phraseAt = [] (double t) { return vocal::Phrase { { t, t + 0.5, 60, "a" }, { t + 0.5, t + 1.0, 62, "a" } }; };
    const auto ready = [] (vocal::TrackRenderer& r) { return waitFor ([&] { return r.getStatus().isReady() && r.getStatus().phrases == 1; }, 10000); };

    const auto first = std::make_shared<KeptSinger> ("voice.onnx:1");
    {
        vocal::TrackRenderer renderer;
        renderer.setScore (first, phraseAt (1.0), {}, RenderQuality::draft);
        REQUIRE (ready (renderer));
        CHECK (first->sung == 1);
    }

    // Opened again, with the phrase somewhere else in the song: not sung, and all of it in its new place.
    const auto again = std::make_shared<KeptSinger> ("voice.onnx:1");
    {
        vocal::TrackRenderer renderer;
        renderer.setScore (again, phraseAt (3.0), {}, RenderQuality::draft);
        REQUIRE (ready (renderer));
        CHECK (again->sung == 0);
        CHECK (levelAt (renderer, 3.1, 3.9) == doctest::Approx (0.1f).epsilon (0.01));
        CHECK (levelAt (renderer, 1.1, 1.9) == 0.0f);
        REQUIRE (renderer.getPhonemes().size() == 1);
        CHECK (renderer.getPhonemes()[0].begin == doctest::Approx (3.1));
        CHECK (renderer.getStatus().missing.size() == 1);

        // An export wants it in full: sung once more, and from then on that one is kept.
        renderer.setScore (again, phraseAt (3.0), {}, RenderQuality::full);
        REQUIRE (ready (renderer));
        CHECK (again->sung == 1);
    }
    {
        vocal::TrackRenderer renderer;
        renderer.setScore (again, phraseAt (1.0), {}, RenderQuality::full);
        REQUIRE (ready (renderer));
        CHECK (again->sung == 1);
        CHECK (levelAt (renderer, 1.1, 1.9) == doctest::Approx (0.5f).epsilon (0.01));
    }

    // The voice's files changed; a voice that isn't kept; one that fails.
    const auto updated = std::make_shared<KeptSinger> ("voice.onnx:2"), quick = std::make_shared<KeptSinger> (juce::String());
    for (const auto& singer : { updated, quick })
    {
        vocal::TrackRenderer renderer;
        renderer.setScore (singer, phraseAt (1.0), {}, RenderQuality::full);
        REQUIRE (ready (renderer));
        CHECK (singer->sung == 1);
    }
    const auto count = filesIn (temp.dir).size();
    const auto failing = std::make_shared<KeptSinger> ("broken.onnx:1");
    failing->fails = true;
    vocal::TrackRenderer renderer;
    renderer.setScore (failing, phraseAt (1.0), {}, RenderQuality::draft);
    REQUIRE (ready (renderer));
    CHECK (renderer.getStatus().problem == "no");
    CHECK (filesIn (temp.dir).size() == count);
}

} // namespace label::test
