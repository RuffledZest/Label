// Sound edits: a note's sounds picked and retimed by hand in the Vocal Editor's phoneme strip.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Project.h"
#include "daw/Vocals.h"
#include "daw/Instruments.h"
#include "vocal/core/VocalScore.h"
#include "vocal/english/English.h"
#include "vocal/utau/Phonemizer.h"
#include "vocal/utau/Synthesizer.h"

namespace label::test
{
using namespace label::vocal;

namespace
{
    juce::String u8 (const char* text)    { return juce::String::fromUTF8 (text); }

    VocalNote sung (double start, double end, int pitch, const char* lyric, std::vector<SoundEdit> sounds = {})
    {
        VocalNote n { start, end, pitch, u8 (lyric), 1.0f };
        n.sounds = std::move (sounds);
        return n;
    }

    std::shared_ptr<const Voicebank> testVoice()
    {
        juce::String error;
        auto bank = Voicebank::load (sharedTestVoicebank(), error);
        REQUIRE_MESSAGE (bank != nullptr, error);
        return bank;
    }

    RenderedPhrase render (const Phrase& phrase)
    {
        static AnalysisCache cache;
        juce::StringArray missing;
        return renderPhrase (*testVoice(), phrase, cache, missing);
    }

    juce::var parsed (const juce::String& json)    { return juce::JSON::parse (json); }
}

TEST_CASE ("sound edits: written only when set, clamped, and kept for the lyric they were made for")
{
    SoundEdits edits { u8 ("か"), { { u8 ("a か"), 25.0f, -10.0f }, {}, { {}, 99999.0f, 0.0f }, {} } };

    juce::DynamicObject note;
    writeSoundEdits (edits, note);
    const auto& list = *note.getProperty ("sounds").getArray();

    // Trailing automatic entries are dropped; an automatic one between edits keeps its place.
    REQUIRE (list.size() == 3);
    CHECK (list[0]["sound"].toString() == u8 ("a か"));
    CHECK ((float) list[0]["lead"] == 25.0f);
    CHECK ((float) list[0]["overlap"] == -10.0f);
    CHECK (list[1].getDynamicObject()->getProperties().isEmpty());
    CHECK ((float) list[2]["lead"] == maxSoundOffsetMs); // clamped
    CHECK (note.getProperty ("soundsFor").toString() == u8 ("か"));

    const auto back = readSoundEdits (juce::var (new juce::DynamicObject (note)));
    REQUIRE (back.sounds.size() == 3);
    CHECK (back.sounds[0] == SoundEdit { u8 ("a か"), 25.0f, -10.0f });
    CHECK (back.sounds[1].isAutomatic());
    CHECK (back.lyric == u8 ("か"));

    // They apply only while the note keeps that lyric.
    CHECK (back.forLyric (u8 ("か")).size() == 3);
    CHECK (back.forLyric (u8 (" か ")).size() == 3);
    CHECK (back.forLyric (u8 ("さ")).empty());

    // Nothing set: nothing written.
    juce::DynamicObject plain;
    writeSoundEdits ({ u8 ("か"), { {}, {} } }, plain);
    CHECK_FALSE (plain.hasProperty ("sounds"));
    CHECK_FALSE (plain.hasProperty ("soundsFor"));

    // Read leniently: junk values become automatic, too many entries are cut, NaN is 0.
    const auto junk = readSoundEdits (parsed (R"({ "sounds": [ { "sound": 5, "lead": "x" }, { "lead": 12 } ], "soundsFor": "ka" })"));
    REQUIRE (junk.sounds.size() == 2);
    CHECK (junk.sounds[0].isAutomatic());
    CHECK (junk.sounds[1].leadMs == 12.0f);

    juce::Array<juce::var> many;
    for (int i = 0; i < 40; ++i)
        many.add (parsed (R"({ "lead": 1 })"));
    auto* o = new juce::DynamicObject();
    o->setProperty ("sounds", many);
    CHECK (readSoundEdits (juce::var (o)).sounds.size() == maxSoundsPerNote);

    CHECK (readSoundEdits (parsed (R"({ "lyric": "ka" })")).isEmpty());
}

TEST_CASE ("phonemizer: a picked sound is sung; one the bank doesn't have falls back to the search")
{
    const auto bank = testVoice();
    juce::StringArray missing;

    const auto picked = phonemize (*bank, { sung (1.0, 1.5, 60, "ka", { { u8 ("さ") } }) }, missing);
    REQUIRE (picked.size() == 1);
    CHECK (picked[0].alias == u8 ("さ"));
    CHECK (picked[0].oto != nullptr);

    const auto unknown = phonemize (*bank, { sung (1.0, 1.5, 60, "ka", { { u8 ("not a sound") } }) }, missing);
    REQUIRE (unknown.size() == 1);
    CHECK (unknown[0].alias == u8 ("か"));
    CHECK (missing.isEmpty());

    // Timing-only edits leave the choice to the phonemizer.
    const auto timed = phonemize (*bank, { sung (1.0, 1.5, 60, "ka", { { {}, 30.0f, 0.0f } }) }, missing);
    CHECK (timed[0].alias == u8 ("か"));

    // The bank lists every sound once, for the picker.
    const auto aliases = bank->aliases();
    CHECK (aliases.contains (u8 ("か")));
    CHECK (aliases.contains (u8 ("ん")));
    CHECK (aliases.size() == (int) bank->size());
}

TEST_CASE ("a lead edit moves where the consonant starts; the vowel stays on the note")
{
    // あ then さ: さ's consonant starts its preutterance before the note at 1.5 s.
    const auto plain = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa") });
    REQUIRE (plain.phonemes.size() == 2);
    const auto autoBegin = plain.phonemes[1].begin;
    const auto autoLead = 1.5 - autoBegin;
    REQUIRE (autoLead > 0.03);

    // 60 ms earlier.
    const auto earlier = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa", { { {}, 60.0f, 0.0f } }) });
    CHECK (earlier.phonemes[1].begin == doctest::Approx (autoBegin - 0.060).epsilon (0.0001));
    CHECK (earlier.phonemes[0].begin == doctest::Approx (plain.phonemes[0].begin)); // the note before is untouched
    CHECK (earlier.audio.getNumSamples() == plain.audio.getNumSamples());

    // Where the "s" now starts, the plain render still sings あ's vowel: noise crosses zero far
    // more often than a voiced vowel. (Samples can't be compared directly: WORLD resynthesises the
    // whole phrase, so a change shifts the waveform's phase after it.)
    const auto crossings = [] (const RenderedPhrase& r, double from, double to)
    {
        const auto first = (int) ((from - r.start) * voiceSampleRate), last = (int) ((to - r.start) * voiceSampleRate);
        int n = 0;
        for (int i = first + 1; i < last; ++i)
            n += (r.audio.getSample (0, i - 1) < 0) != (r.audio.getSample (0, i) < 0) ? 1 : 0;
        return n / (to - from);
    };
    const auto loudness = [] (const RenderedPhrase& r, double from, double to)
    {
        const auto first = (int) ((from - r.start) * voiceSampleRate), last = (int) ((to - r.start) * voiceSampleRate);
        return r.audio.getRMSLevel (0, first, last - first);
    };
    const auto window = std::make_pair (autoBegin - 0.045, autoBegin - 0.005);
    CHECK (crossings (earlier, window.first, window.second) > 2.0 * crossings (plain, window.first, window.second));
    // The vowel is the same, on the same note.
    CHECK (loudness (earlier, 1.7, 1.9) == doctest::Approx (loudness (plain, 1.7, 1.9)).epsilon (0.05));
    CHECK (crossings (earlier, 1.7, 1.9) == doctest::Approx (crossings (plain, 1.7, 1.9)).epsilon (0.05));

    // Later: squeezed, but never below a quarter of the recorded lead.
    const auto later = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa", { { {}, -10.0f, 0.0f } }) });
    CHECK (later.phonemes[1].begin == doctest::Approx (autoBegin + 0.010).epsilon (0.0001));

    const auto squeezed = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa", { { {}, -2000.0f, 0.0f } }) });
    CHECK (1.5 - squeezed.phonemes[1].begin == doctest::Approx (autoLead / 4).epsilon (0.001));

    // Never back past the previous note's start.
    const auto far = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa", { { {}, 2000.0f, 0.0f } }) });
    CHECK (far.phonemes[1].begin == doctest::Approx (1.01).epsilon (0.0001));
}

TEST_CASE ("an overlap edit changes the crossfade with the sound before, within the sound's lead")
{
    const auto plain = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa") });
    const auto autoOverlap = plain.phonemes[1].overlap;
    const auto lead = 1.5 - plain.phonemes[1].begin;
    CHECK (plain.phonemes[0].overlap == 0.0); // the first sound has nothing before it
    REQUIRE (autoOverlap > 0.0);

    const auto longer = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa", { { {}, 0.0f, 15.0f } }) });
    CHECK (longer.phonemes[1].overlap == doctest::Approx (autoOverlap + 0.015).epsilon (0.0001));

    const auto most = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa", { { {}, 0.0f, 2000.0f } }) });
    CHECK (most.phonemes[1].overlap == doctest::Approx (lead).epsilon (0.0001));

    const auto none = render ({ sung (1.0, 1.5, 60, "a"), sung (1.5, 2.0, 62, "sa", { { {}, 0.0f, -2000.0f } }) });
    CHECK (none.phonemes[1].overlap == doctest::Approx (0.005)); // the shortest crossfade there is
}

TEST_CASE ("English: each sound of a word keeps its own edit")
{
    // "sweet" sings several sounds on one note; give each a different lead to tell them apart.
    std::vector<SoundEdit> edits;
    for (int k = 0; k < 6; ++k)
        edits.push_back ({ {}, (float) (k + 1), 0.0f });

    auto word = sung (1.0, 2.0, 60, "sweet", edits);
    word.source = 7;
    const auto notes = english::toJapanese ({ word }, *testVoice());

    std::vector<const VocalNote*> sounding;
    for (const auto& n : notes)
        if (n.source == 7 && n.lyric != "+")
            sounding.push_back (&n);

    std::sort (sounding.begin(), sounding.end(), [] (auto* a, auto* b) { return a->start < b->start; });
    REQUIRE (sounding.size() >= 2);

    for (size_t k = 0; k < sounding.size(); ++k)
    {
        REQUIRE (sounding[k]->sounds.size() == 1);
        CHECK (sounding[k]->sounds[0].leadMs == (float) (k + 1));
    }
}

TEST_CASE ("a vocal note keeps its sound edits through save and reopen, and drops them when its lyric changes")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
    auto* vocal = vocals::pluginOf (*track);
    REQUIRE (vocal != nullptr);
    vocal->setVoiceFolder (sharedTestVoicebank(), nullptr);

    auto clip = track->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
    REQUIRE (clip != nullptr);
    auto* a = clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    auto* b = clip->getSequence().addNote (62, tracktion::BeatPosition::fromBeats (1), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    vocals::setLyric (*a, u8 ("あ"), nullptr);
    vocals::setLyric (*b, u8 ("さ"), nullptr);

    const SoundEdits edits { u8 ("さ"), { { u8 ("し"), 30.0f, 5.0f } } };
    vocals::setSoundEdits (*b, edits, nullptr);
    CHECK (vocals::soundEditsOf (*b) == edits);
    CHECK (vocals::soundEditsOf (*a).isEmpty());

    // The renderer gets them for the note that has them.
    auto notes = vocals::notesOf (*track);
    REQUIRE (notes.size() == 2);
    CHECK (notes[0].sounds.empty());
    REQUIRE (notes[1].sounds.size() == 1);
    CHECK (notes[1].sounds[0].sound == u8 ("し"));

    // project.json carries them and reopens the same.
    const auto json = song->toJson();
    const auto& written = json["tracks"][0]["clips"][0]["notes"][1];
    CHECK (written["sounds"][0]["sound"].toString() == u8 ("し"));
    CHECK (written["soundsFor"].toString() == u8 ("さ"));
    CHECK_FALSE (json["tracks"][0]["clips"][0]["notes"][0].hasProperty ("sounds"));

    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (json));

    // Undoable (one step of its own, as the app makes each edit), and clearing them removes them.
    edit.getUndoManager().beginNewTransaction();
    vocals::setSoundEdits (*b, {}, &edit.getUndoManager());
    CHECK (vocals::soundEditsOf (*b).isEmpty());
    edit.getUndoManager().undo();
    CHECK (vocals::soundEditsOf (*b) == edits);

    // A new lyric sings automatically (the edits stay stored, for undo and for the lyric coming back).
    vocals::setLyric (*b, u8 ("た"), nullptr);
    CHECK (vocals::notesOf (*track)[1].sounds.empty());
    vocals::setLyric (*b, u8 ("さ"), nullptr);
    CHECK (vocals::notesOf (*track)[1].sounds.size() == 1);
}

TEST_CASE ("an edited note renders again, and the renderer reports the new timing")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
    auto* vocal = vocals::pluginOf (*track);
    vocal->setVoiceFolder (sharedTestVoicebank(), nullptr);

    auto clip = track->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
    auto* a = clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    auto* b = clip->getSequence().addNote (62, tracktion::BeatPosition::fromBeats (1), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    vocals::setLyric (*a, u8 ("あ"), nullptr);
    vocals::setLyric (*b, u8 ("さ"), nullptr);

    auto& renderer = vocal->getRenderer();
    vocals::updateRenderer (*track);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 30000));
    REQUIRE (renderer.getPhonemes().size() == 2);
    const auto before = renderer.getPhonemes()[1];
    const auto generation = renderer.getStatus().generation;

    vocals::setSoundEdits (*b, { u8 ("さ"), { { u8 ("し"), 40.0f, 0.0f } } }, nullptr);
    vocals::updateRenderer (*track);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady() && renderer.getStatus().generation != generation; }, 30000));

    const auto after = renderer.getPhonemes()[1];
    CHECK (after.alias == u8 ("し"));
    CHECK (after.source == before.source);
    CHECK (after.begin < before.begin - 0.02);
}

TEST_CASE ("the Label Vocal plugin's score carries sound edits")
{
    Score score;
    ScoreNote n;
    n.start = 1;
    n.lyric = u8 ("か");
    n.sounds = { u8 ("か"), { { u8 ("さ"), -5.0f, 3.0f } } };
    score.notes.push_back (n);

    juce::DynamicObject object;
    writeJson (score, object);
    const auto back = readJson (juce::var (new juce::DynamicObject (object)));
    REQUIRE (back.notes.size() == 1);
    CHECK (back.notes[0].sounds == n.sounds);

    const auto sungNotes = notesInSeconds (back, 120.0);
    REQUIRE (sungNotes.size() == 1);
    REQUIRE (sungNotes[0].sounds.size() == 1);
    CHECK (sungNotes[0].sounds[0].sound == u8 ("さ"));

    // Another lyric: sung automatically.
    score.notes[0].lyric = u8 ("た");
    CHECK (notesInSeconds (score, 120.0)[0].sounds.empty());
}

} // namespace label::test
