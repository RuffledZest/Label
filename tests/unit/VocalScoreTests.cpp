// vocal::Score: a vocal part in beats, outside Tracktion (what the Label Vocal plugin keeps), its
// JSON (the same shape as a vocal clip in project.json), MIDI import and typed lyric lines.
#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Vocals.h"
#include "vocal/core/VocalScore.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::String u8 (const char* s)    { return juce::String::fromUTF8 (s); }

    vocal::Score sampleScore()
    {
        vocal::Score s;
        s.notes.push_back ({ 0.0, 1.0, 69, 100, u8 ("さ"), {} });
        s.notes.push_back ({ 1.0, 0.5, 71, 80, u8 ("く"), { 0.5f, 6.0f, 0.2f, 0.1f } });
        s.notes.push_back ({ 1.5, 1.5, 72, 127, {}, {} });
        s.curves[(size_t) vocal::Param::pitch] = { { 0.0, 0.0f }, { 1.0, 100.0f }, { 2.0, -50.0f } };
        s.curves[(size_t) vocal::Param::breath] = { { 0.5, 0.25f } };
        s.strength = 1.5f;
        return s;
    }

    vocal::Score roundTrip (const vocal::Score& score)
    {
        juce::DynamicObject::Ptr object = new juce::DynamicObject();
        vocal::writeJson (score, *object);
        return vocal::readJson (juce::JSON::parse (juce::JSON::toString (juce::var (object.get()))));
    }

    /** A MIDI track's bytes, so a test can put Shift-JIS lyrics in it as a Japanese file would. */
    juce::MidiMessage lyricEvent (const void* bytes, int size, double tick)
    {
        auto m = juce::MidiMessage (juce::MidiMessage::textMetaEvent (5, juce::String (std::string (size, 'x'))));
        // textMetaEvent writes [FF 05 len text]; overwrite the text with the raw bytes.
        auto data = juce::MemoryBlock (m.getRawData(), (size_t) m.getRawDataSize());
        data.copyFrom (bytes, (int) data.getSize() - size, (size_t) size);
        auto raw = juce::MidiMessage (data.getData(), (int) data.getSize());
        raw.setTimeStamp (tick);
        return raw;
    }
}

TEST_CASE ("score: JSON round trip keeps notes, lyrics, expression, curves and strength")
{
    const auto score = vocal::tidied (sampleScore());
    CHECK (roundTrip (score) == score);

    // Automatic expression (negative) isn't written at all.
    juce::DynamicObject::Ptr object = new juce::DynamicObject();
    vocal::writeJson (score, *object);
    const auto first = (*object->getProperty ("notes").getArray())[0];
    CHECK_FALSE (first.hasProperty ("vibratoDepth"));
    CHECK_FALSE (first.hasProperty ("glide"));
    CHECK ((*object->getProperty ("notes").getArray())[2].hasProperty ("lyric") == false);
    CHECK (object->getProperty ("curves").hasProperty ("pitch"));
    CHECK_FALSE (object->getProperty ("curves").hasProperty ("volume"));
}

TEST_CASE ("score: reading is lenient (bad notes skipped, values clamped, order fixed)")
{
    const auto parsed = juce::JSON::parse (u8 (R"({
        "notes": [
            { "pitch": 72, "start": 2, "length": 1, "lyric": " ら " },
            { "pitch": 60, "start": "soon", "length": 1 },
            { "pitch": 300, "start": 0, "length": 1, "velocity": 0, "glide": 5, "vibratoRate": 50 },
            { "pitch": 64, "start": 1, "length": 0 },
            "not a note"
        ],
        "curves": { "volume": [0, -100, 1, 0, 2], "nonsense": [0, 1], "pitch": "x" },
        "expression": 9
    })"));

    const auto score = vocal::readJson (parsed);
    REQUIRE (score.notes.size() == 2);
    CHECK (score.notes[0].start == 0.0);
    CHECK (score.notes[0].pitch == 127);
    CHECK (score.notes[0].velocity == 1);
    CHECK (score.notes[0].expression.glide == 1.0f);         // Label's limits
    CHECK (score.notes[0].expression.vibratoRate == 12.0f);
    CHECK (score.notes[0].expression.vibratoDepth == -1.0f); // automatic
    CHECK (score.notes[1].lyric == u8 ("ら"));
    const auto& volume = score.curves[(size_t) vocal::Param::volume];
    REQUIRE (volume.size() == 2);
    CHECK (volume[0].second == -48.0f);
    CHECK (score.curves[(size_t) vocal::Param::pitch].empty());
    CHECK (score.strength == 2.0f);

    CHECK (vocal::readJson ({}).isEmpty());
}

TEST_CASE ("score: in seconds at a tempo, for the renderer")
{
    const auto score = vocal::tidied (sampleScore());
    const auto notes = vocal::notesInSeconds (score, 90.0);
    REQUIRE (notes.size() == 3);
    CHECK (notes[1].start == doctest::Approx (1.0 * 60 / 90));
    CHECK (notes[1].end == doctest::Approx (1.5 * 60 / 90));
    CHECK (notes[1].velocity == doctest::Approx (0.8));
    CHECK (notes[1].expression.vibratoDepth == 0.5f);
    CHECK (notes[2].lyric == vocal::defaultLyric);
    CHECK (notes[2].source == 2);

    const auto e = vocal::expressionInSeconds (score, 120.0);
    CHECK (e.strength == 1.5f);
    CHECK (e[vocal::Param::pitch].valueAt (0.25) == doctest::Approx (50.0f)); // halfway to beat 1
    CHECK (e[vocal::Param::volume].isEmpty());
}

TEST_CASE ("score: reads a vocal clip exactly as Label's project.json writes it")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);

    auto clip = track->insertMIDIClip ("Verse", { tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (4.0) }, nullptr);
    REQUIRE (clip != nullptr);

    const auto expected = vocal::tidied (sampleScore());
    for (const auto& n : expected.notes)
    {
        auto* note = clip->getSequence().addNote (n.pitch, tracktion::BeatPosition::fromBeats (n.start),
                                                  tracktion::BeatDuration::fromBeats (n.length), n.velocity, 0, nullptr);
        REQUIRE (note != nullptr);
        if (n.lyric.isNotEmpty())
            vocals::setLyric (*note, n.lyric, nullptr);
        vocals::setExpression (*note, n.expression, nullptr);
    }

    for (int p = 0; p < (int) vocal::Param::count; ++p)
        vocals::setCurve (*clip, (vocal::Param) p, expected.curves[(size_t) p], nullptr);

    const auto project = format::write (edit, temp.dir);
    const auto clipJson = project["tracks"][0]["clips"][0];
    REQUIRE (clipJson.isObject());

    const auto read = vocal::readJson (clipJson);
    CHECK (read.notes == expected.notes);
    CHECK (read.curves == expected.curves);
}

TEST_CASE ("score: a MIDI file's notes and lyrics (UTF-8 and Shift-JIS, karaoke marks)")
{
    juce::MidiMessageSequence vocal, piano;
    const auto note = [] (juce::MidiMessageSequence& seq, int pitch, double from, double to)
    {
        seq.addEvent (juce::MidiMessage::noteOn (1, pitch, (juce::uint8) 100), from);
        seq.addEvent (juce::MidiMessage::noteOff (1, pitch), to);
    };

    // 480 ticks a beat. The vocal part: さ く ら with lyrics; a piano part with more notes.
    note (vocal, 69, 0, 480);
    note (vocal, 71, 480, 960);
    note (vocal, 72, 960, 1920);
    note (vocal, 74, 1920, 2400);
    vocal.addEvent (juce::MidiMessage::textMetaEvent (5, u8 ("さ")), 0);

    const unsigned char ku[] { 0x82, 0xad };   // く in Shift-JIS
    vocal.addEvent (lyricEvent (ku, 2, 482));  // a couple of ticks late still counts
    vocal.addEvent (juce::MidiMessage::textMetaEvent (5, "/ra"), 960);
    vocal.addEvent (juce::MidiMessage::textMetaEvent (5, "hel-"), 1920);

    for (int i = 0; i < 8; ++i)
        note (piano, 48 + i, i * 240, i * 240 + 200);

    juce::MidiFile file;
    file.setTicksPerQuarterNote (480);
    file.addTrack (piano);
    file.addTrack (vocal);

    juce::MemoryOutputStream out;
    REQUIRE (file.writeTo (out));
    juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
    juce::MidiFile reread;
    REQUIRE (reread.readFrom (in));

    juce::String error;
    const auto score = vocal::readMidiFile (reread, error);
    CHECK (error.isEmpty());
    REQUIRE (score.notes.size() == 4);  // the track with lyrics, though the piano has more notes
    CHECK (score.notes[0].lyric == u8 ("さ"));
    CHECK (score.notes[1].lyric == u8 ("く"));
    CHECK (score.notes[2].lyric == "ra");
    CHECK (score.notes[3].lyric == "hel");
    CHECK (score.notes[2].start == 2.0);
    CHECK (score.notes[2].length == 2.0);
    CHECK (score.notes[1].pitch == 71);

    // No lyrics anywhere: the track with the most notes.
    juce::MidiFile plain;
    plain.setTicksPerQuarterNote (96);
    plain.addTrack (piano);
    const auto pianoScore = vocal::readMidiFile (plain, error);
    CHECK (pianoScore.notes.size() == 8);
    CHECK (pianoScore.notes[1].start == doctest::Approx (2.5));

    juce::MidiFile empty;
    empty.setTicksPerQuarterNote (96);
    empty.addTrack (juce::MidiMessageSequence());
    error = {};
    CHECK (vocal::readMidiFile (empty, error).notes.empty());
    CHECK (error.isNotEmpty());
}

TEST_CASE ("score: a typed lyric line goes to the notes in order")
{
    auto score = vocal::tidied (sampleScore());
    vocal::applyLyrics (score, "ka ra", "ja");
    CHECK (score.notes[0].lyric == u8 ("か"));
    CHECK (score.notes[1].lyric == u8 ("ら"));
    CHECK (score.notes[2].lyric.isEmpty()); // past the line: as it was

    vocal::applyLyrics (score, "amazing", "en");
    CHECK (score.notes[0].lyric == "amazing");
    CHECK (score.notes[1].lyric == "+");
    CHECK (score.notes[2].lyric == "+");
}

TEST_CASE ("score: a lyric line onto chosen notes, from a note, and making new notes")
{
    // Onto the notes listed, in time order whatever order they were listed in.
    auto score = vocal::tidied (sampleScore());
    auto r = vocal::applyLyrics (score, vocal::splitLyrics ("ka ra su", "ja"), { { 2, 1 }, 0, false });
    CHECK (r.assigned == 2);
    CHECK (r.unused == 1);
    CHECK (r.created == 0);
    CHECK (score.notes[0].lyric == u8 ("さ"));  // not listed: kept
    CHECK (score.notes[1].lyric == u8 ("か"));
    CHECK (score.notes[2].lyric == u8 ("ら"));

    // From a note on; indices out of range are ignored, listed twice count once.
    score = vocal::tidied (sampleScore());
    r = vocal::applyLyrics (score, vocal::splitLyrics ("ha na", "ja"), { {}, 1, false });
    CHECK (r.assigned == 2);
    CHECK (score.notes[0].lyric == u8 ("さ"));
    CHECK (score.notes[1].lyric == u8 ("は"));
    CHECK (score.notes[2].lyric == u8 ("な"));
    r = vocal::applyLyrics (score, vocal::splitLyrics ("a", "ja"), { { 7, -1, 0, 0 }, 0, false });
    CHECK (r.assigned == 1);
    CHECK (score.notes[0].lyric == u8 ("あ"));

    // Left over syllables become notes after the last one, shaped like the last target.
    score = vocal::tidied (sampleScore());
    r = vocal::applyLyrics (score, vocal::splitLyrics ("a i u e", "ja"), { { 1 }, 0, true });
    CHECK (r.assigned == 1);
    CHECK (r.created == 3);
    CHECK (r.unused == 0);
    REQUIRE (score.notes.size() == 6);
    CHECK (score.notes[3].start == doctest::Approx (3.0));  // the last note ends at 3
    CHECK (score.notes[3].length == doctest::Approx (0.5)); // as long as note 1
    CHECK (score.notes[3].pitch == 71);
    CHECK (score.notes[4].start == doctest::Approx (3.5));
    CHECK (score.notes[5].lyric == u8 ("え"));
    CHECK (vocal::tidied (score) == score); // still in order

    // An empty score: a beat each at middle C from the start.
    vocal::Score empty;
    r = vocal::applyLyrics (empty, vocal::splitLyrics ("sa ku", "ja"), { {}, 0, true });
    CHECK (r.created == 2);
    REQUIRE (empty.notes.size() == 2);
    CHECK (empty.notes[0].start == 0.0);
    CHECK (empty.notes[1].start == 1.0);
    CHECK (empty.notes[1].pitch == 60);
}

TEST_CASE ("score: a Lyric sheet line onto a phrase (planLyricLine)")
{
    using label::vocal::planLyricLine;
    const juce::StringArray three { u8 ("さ"), u8 ("く"), u8 ("ら") }; // u8: JUCE reads char* literals as Latin-1

    // One syllable per note.
    auto plan = planLyricLine (three, 3);
    CHECK (plan.lyrics == three);
    CHECK (plan.split.isEmpty());

    // Fewer syllables: the notes left over hold the last one.
    plan = planLyricLine (three, 5);
    CHECK (plan.lyrics == juce::StringArray { u8 ("さ"), u8 ("く"), u8 ("ら"), "+", "+" });
    CHECK (plan.split.isEmpty());

    // More syllables: the last note sings its own, then the rest on its split parts.
    plan = planLyricLine (juce::StringArray { "a", "ma", "zi", "ng" }, 2);
    CHECK (plan.lyrics == juce::StringArray { "a", "ma" });
    CHECK (plan.split == juce::StringArray { "zi", "ng" });
}

TEST_CASE ("lyrics in a language that is neither Japanese nor English: one note per word or Chinese character")
{
    const auto zh = [] (const char* text) { return vocal::splitLyrics (juce::String::fromUTF8 (text), "zh"); };
    CHECK (zh ("ni hao  ma\n+ R") == juce::StringArray { "ni", "hao", "ma", "+", "R" });
    CHECK (zh ("\xe4\xbd\xa0\xe5\xa5\xbd ma") == juce::StringArray { juce::String::fromUTF8 ("\xe4\xbd\xa0"), juce::String::fromUTF8 ("\xe5\xa5\xbd"), "ma" });
    CHECK (vocal::splitLyrics ("nihao", "ja") != juce::StringArray { "nihao" }); // romaji, by mora
}

TEST_CASE ("a lyrics language is a short code: anything else is Japanese")
{
    for (const auto* code : { "ja", "en", "zh", "yue", "zh-CN" })
        CHECK (vocal::languageCode (code) == code);

    for (const auto* wrong : { "", " ", "../en", "en/aa", "1", "a language with a long name" })
    {
        CAPTURE (wrong);
        CHECK (vocal::languageCode (wrong) == "ja");
    }
}
