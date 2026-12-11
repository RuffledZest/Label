// Songs from other tools (vocal/core/ScoreImport, Vocal Pro step 7): UTAU's UST, OpenUtau's USTX
// and MIDI files, read into quarter-note beats with their tempo changes, time signature, lyrics,
// voices and vibrato. The files here are written by hand from the formats as documented.
#include "TestHelpers.h"

#include "vocal/core/ScoreImport.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::String u8 (const char* s)    { return juce::String::fromUTF8 (s); }
}

TEST_CASE ("Song import: lyrics as UTAU and OpenUtau write them, and the language they're in")
{
    CHECK (vocal::importedLyric (u8 ("か")) == u8 ("か"));
    CHECK (vocal::importedLyric (u8 ("a か")) == u8 ("か"));
    CHECK (vocal::importedLyric (u8 ("- さ")) == u8 ("さ"));
    CHECK (vocal::importedLyric ("+~") == "+");
    CHECK (vocal::importedLyric ("+*") == "+");
    CHECK (vocal::importedLyric ("R") == "");
    CHECK (vocal::importedLyric ("  ") == "");
    CHECK (vocal::importedLyric ("hello world") == "hello world");   // not a VCV prefix

    const auto notes = [] (std::initializer_list<const char*> lyrics)
    {
        std::vector<vocal::ScoreNote> out;
        for (const auto* l : lyrics)
        {
            vocal::ScoreNote n;
            n.lyric = juce::String::fromUTF8 (l);
            out.push_back (n);
        }
        return out;
    };
    CHECK (vocal::guessLanguage (notes ({ "さ", "く", "ら", "+" })) == "ja");
    CHECK (vocal::guessLanguage (notes ({ "sa", "ku", "ra" })) == "ja");
    CHECK (vocal::guessLanguage (notes ({ "amazing", "grace", "how", "sweet" })) == "en");
    CHECK (vocal::guessLanguage (notes ({ "+", "-" })) == "");
}

TEST_CASE ("Song import: a UST's notes, rests, tempo changes, voice, loudness and vibrato")
{
    const auto ust = u8 (
        "[#VERSION]\r\nUST Version1.2\r\n"
        "[#SETTING]\r\nTempo=120.00\r\nTracks=1\r\nProjectName=Sakura\r\nVoiceDir=%VOICE%teto\r\nTool1=wavtool.exe\r\n"
        "[#0000]\r\nLength=480\r\nLyric=R\r\nNoteNum=60\r\n"                       // a rest: beat 0-1
        "[#0001]\r\nLength=480\r\nLyric=- さ\r\nNoteNum=69\r\nIntensity=80\r\n"       // beat 1
        "[#0002]\r\nLength=960\r\nLyric=a く\r\nNoteNum=71\r\nVBR=50,200,40,10,10,0,0\r\n" // beats 2-4, vibrato on the last half
        "[#0003]\r\nLength=480\r\nLyric=ら\r\nNoteNum=72\r\nTempo=60\r\n"           // beat 4: 60 BPM from here
        "[#0004]\r\nLength=480\r\nLyric=ー\r\nNoteNum=72\r\n"
        "[#TRACKEND]\r\n");

    juce::String error;
    const auto song = vocal::readUst (ust, error);
    CHECK (error.isEmpty());
    CHECK (song.format == "UST");
    REQUIRE (song.tempos.size() == 2);
    CHECK (song.tempos[0] == std::pair (0.0, 120.0));
    CHECK (song.tempos[1] == std::pair (4.0, 60.0));
    CHECK_FALSE (song.hasTimeSignature);

    REQUIRE (song.parts.size() == 1);
    const auto& part = song.parts[0];
    CHECK (part.name == "Sakura");
    CHECK (part.voice == "%VOICE%teto");
    CHECK (part.language == "ja");
    CHECK (part.vocal);
    REQUIRE (part.notes.size() == 4);

    CHECK (part.notes[0].start == doctest::Approx (1.0));
    CHECK (part.notes[0].lyric == u8 ("さ"));
    CHECK (part.notes[0].pitch == 69);
    CHECK (part.notes[0].velocity == 80);
    CHECK (part.notes[1].lyric == u8 ("く"));
    CHECK (part.notes[1].length == doctest::Approx (2.0));
    CHECK (part.notes[1].velocity == 100);
    // Vibrato: 40 cents, every 200 ms, over the last half of a 1 s note.
    CHECK (part.notes[1].expression.vibratoDepth == doctest::Approx (0.4f));
    CHECK (part.notes[1].expression.vibratoRate == doctest::Approx (5.0f));
    CHECK (part.notes[1].expression.vibratoDelay == doctest::Approx (0.5f));
    CHECK (part.notes[0].expression.vibratoDepth < 0);   // none given: Label's own
    CHECK (part.notes[2].start == doctest::Approx (4.0));
    CHECK (part.notes[3].lyric == u8 ("ー"));

    CHECK (song.secondsAt (4.0) == doctest::Approx (2.0));
    CHECK (song.secondsAt (5.0) == doctest::Approx (3.0));

    CHECK (vocal::readUst ("[#SETTING]\nTempo=120\n[#TRACKEND]\n", error).parts.empty());
    CHECK (error.contains ("no notes"));
}

TEST_CASE ("Song import: a USTX's tracks, parts, singers, tempos, time signature and vibrato")
{
    const auto ustx = u8 (R"(name: Duet
ustx_version: '0.6'
resolution: 480
time_signatures:
- bar_position: 0
  beat_per_bar: 3
  beat_unit: 4
tempos:
- position: 0
  bpm: 100
- position: 1920
  bpm: 140
tracks:
- singer: 重音テト
  phonemizer: OpenUtau.Plugin.Builtin.JapaneseVCVPhonemizer
  track_name: Teto
- singer: Milk
  phonemizer: OpenUtau.Plugin.Builtin.ArpasingPhonemizer
voice_parts:
- name: Verse
  track_no: 0
  position: 960
  notes:
  - position: 0
    duration: 480
    tone: 64
    lyric: さ
    vibrato: {length: 0, period: 175, depth: 25, in: 10, out: 10, shift: 0, drift: 0}
  - position: 480
    duration: 960
    tone: 66
    lyric: +~
    vibrato: {length: 50, period: 200, depth: 30, in: 10, out: 10, shift: 0, drift: 0}
- name: Chorus
  track_no: 1
  position: 0
  notes:
  - position: 0
    duration: 480
    tone: 60
    lyric: grace
wave_parts:
- name: backing.wav
  track_no: 2
  position: 0
)");

    juce::String error;
    const auto song = vocal::readUstx (ustx, error);
    CHECK (error.isEmpty());
    CHECK (song.format == "USTX");
    CHECK (song.hasTimeSignature);
    CHECK (song.numerator == 3);
    CHECK (song.denominator == 4);
    REQUIRE (song.tempos.size() == 2);
    CHECK (song.tempos[1] == std::pair (4.0, 140.0));

    REQUIRE (song.parts.size() == 2);
    const auto& teto = song.parts[0];
    CHECK (teto.name == "Teto");
    CHECK (teto.voice == u8 ("重音テト"));
    CHECK (teto.language == "ja");
    REQUIRE (teto.notes.size() == 2);
    CHECK (teto.notes[0].start == doctest::Approx (2.0));   // part at 960 ticks
    CHECK (teto.notes[0].expression.vibratoDepth < 0);      // length 0: no vibrato given
    CHECK (teto.notes[1].lyric == "+");
    CHECK (teto.notes[1].start == doctest::Approx (3.0));
    // Beats 3-5 at 100 BPM to beat 4, then 140: 0.6 s + 0.4286 s; vibrato on its last half.
    CHECK (teto.notes[1].expression.vibratoDepth == doctest::Approx (0.3f));
    CHECK (teto.notes[1].expression.vibratoDelay == doctest::Approx ((0.6 + 60.0 / 140.0) / 2.0).epsilon (0.001));

    const auto& milk = song.parts[1];
    CHECK (milk.name == "Vocal 2");
    CHECK (milk.voice == "Milk");
    CHECK (milk.language == "en");
    CHECK (song.warnings.joinIntoString (" ").contains ("Audio parts were left out (1)"));

    CHECK (vocal::readUstx ("name: [unclosed", error).parts.empty());
    CHECK (error.contains ("couldn't be read"));
    CHECK (vocal::readUstx ("just text", error).parts.empty());
}

TEST_CASE ("Song import: a MIDI file's tracks: with lyrics a vocal part, without an instrument part, drums left out")
{
    juce::MidiFile file;
    file.setTicksPerQuarterNote (96);

    juce::MidiMessageSequence conductor;
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0);        // 120 BPM
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (6, 8), 0);
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent (1000000), 384);     // 60 BPM at beat 4
    file.addTrack (conductor);

    juce::MidiMessageSequence vocal;
    vocal.addEvent (juce::MidiMessage::textMetaEvent (3, "Melody"), 0);
    const char* syllables[] = { "sa", "ku", "ra" };
    for (int i = 0; i < 3; ++i)
    {
        vocal.addEvent (juce::MidiMessage::textMetaEvent (5, syllables[i]), i * 96);
        vocal.addEvent (juce::MidiMessage::noteOn (1, 69 + i, (juce::uint8) 100), i * 96);
        vocal.addEvent (juce::MidiMessage::noteOff (1, 69 + i), i * 96 + 90);
    }
    file.addTrack (vocal);

    juce::MidiMessageSequence bass;
    bass.addEvent (juce::MidiMessage::noteOn (2, 40, (juce::uint8) 90), 0);
    bass.addEvent (juce::MidiMessage::noteOff (2, 40), 192);
    file.addTrack (bass);

    juce::MidiMessageSequence drums;
    drums.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), 0);
    drums.addEvent (juce::MidiMessage::noteOff (10, 36), 48);
    file.addTrack (drums);

    // Through the file format, as a .mid on disk would be.
    juce::MemoryOutputStream out;
    REQUIRE (file.writeTo (out));
    juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
    juce::MidiFile read;
    REQUIRE (read.readFrom (in));

    juce::String error;
    const auto song = vocal::readMidiSong (read, error);
    CHECK (error.isEmpty());
    CHECK (song.hasTimeSignature);
    CHECK (song.numerator == 6);
    CHECK (song.denominator == 8);
    REQUIRE (song.tempos.size() == 2);
    CHECK (song.tempos[0].second == doctest::Approx (120.0));
    CHECK (song.tempos[1].first == doctest::Approx (4.0));
    CHECK (song.tempos[1].second == doctest::Approx (60.0));

    REQUIRE (song.parts.size() == 2);
    CHECK (song.parts[0].name == "Melody");
    CHECK (song.parts[0].vocal);
    CHECK (song.parts[0].language == "ja");
    REQUIRE (song.parts[0].notes.size() == 3);
    CHECK (song.parts[0].notes[2].lyric == "ra");
    CHECK (song.parts[0].notes[1].start == doctest::Approx (1.0));
    CHECK_FALSE (song.parts[1].vocal);
    CHECK (song.parts[1].notes[0].length == doctest::Approx (2.0));
    CHECK (song.warnings.joinIntoString (" ").contains ("drum track"));
}

TEST_CASE ("Song import: files by extension, and what isn't one")
{
    TempFolder temp;
    CHECK (vocal::isSongFile (temp.dir.getChildFile ("a.ust")));
    CHECK (vocal::isSongFile (temp.dir.getChildFile ("a.USTX")));
    CHECK (vocal::isSongFile (temp.dir.getChildFile ("a.mid")));
    CHECK_FALSE (vocal::isSongFile (temp.dir.getChildFile ("a.wav")));

    juce::String error;
    const auto ust = temp.dir.getChildFile ("song.ust");
    REQUIRE (ust.replaceWithText ("[#SETTING]\nTempo=90\n[#0000]\nLength=480\nLyric=a\nNoteNum=60\n[#TRACKEND]\n"));
    const auto song = vocal::importSong (ust, error);
    REQUIRE (song.parts.size() == 1);
    CHECK (song.tempos.front().second == doctest::Approx (90.0));
    CHECK (song.parts[0].name == "song");   // no project name: the file's

    REQUIRE (ust.replaceWithText (u8 ("[#SETTING]\nProjectName=新規プロジェクト\n[#0000]\nLength=480\nLyric=a\nNoteNum=60\n")));
    CHECK (vocal::importSong (ust, error).parts[0].name == "song");   // UTAU's "New Project" says nothing either

    const auto bad = temp.dir.getChildFile ("bad.mid");
    REQUIRE (bad.replaceWithText ("not midi"));
    CHECK (vocal::importSong (bad, error).parts.empty());
    CHECK (error.contains ("isn't a MIDI file"));
    CHECK (vocal::importSong (temp.dir.getChildFile ("gone.ust"), error).parts.empty());
}
