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

namespace
{
    /** The imported curve's value at a beat, as Label reads a curve (straight lines between points). */
    float curveAt (const std::vector<std::pair<double, float>>& curve, double beat)
    {
        vocal::Curve c;
        c.points = curve;
        return c.valueAt (beat);
    }
}

TEST_CASE ("Song import: beats and seconds on a UST's tempo map, both ways")
{
    vocal::ImportedSong song;
    song.tempos = { { 0.0, 120.0 }, { 4.0, 60.0 } };
    for (const auto beat : { 0.0, 1.5, 4.0, 5.25 })
        CHECK (song.beatAt (song.secondsAt (beat)) == doctest::Approx (beat));
    CHECK (song.beatAt (3.0) == doctest::Approx (5.0));
}

TEST_CASE ("Song import: UTAU's pitch bends (Mode2) become the pitch curve, against flat notes")
{
    // 120 BPM: a beat is 500 ms. Bends in ms from the note's start, tenths of a semitone.
    const auto ust = u8 (
        "[#SETTING]\r\nTempo=120\r\n"
        // C4 at beat 0: flat until 0 ms, then straight up half a semitone by 100 ms, held.
        "[#0000]\r\nLength=480\r\nLyric=あ\r\nNoteNum=60\r\nPBS=-40;0\r\nPBW=40,100\r\nPBY=0,5\r\nPBM=,s\r\n"
        // D4 right after: starts at C4's pitch (snapped), 50 ms before its start, straight to D4 50 ms in.
        "[#0001]\r\nLength=480\r\nLyric=い\r\nNoteNum=62\r\nPBS=-50;3\r\nPBW=100\r\nPBY=0\r\nPBM=s\r\n"
        "[#0002]\r\nLength=480\r\nLyric=R\r\nNoteNum=60\r\n"
        // E4 after a rest: its first point isn't snapped (70 cents sharp), held.
        "[#0003]\r\nLength=480\r\nLyric=う\r\nNoteNum=64\r\nPBS=0;7\r\nPBW=100\r\nPBY=7\r\n"
        // G4: a first point alone isn't a bend: flat.
        "[#0004]\r\nLength=480\r\nLyric=え\r\nNoteNum=67\r\nPBS=0;9\r\n"
        "[#TRACKEND]\r\n");

    juce::String error;
    const auto song = vocal::readUst (ust, error);
    REQUIRE (song.parts.size() == 1);
    const auto& curve = song.parts[0].pitchCurve;
    REQUIRE_FALSE (curve.empty());
    CHECK (song.warnings.joinIntoString (" ").contains ("automatic pitch off"));

    // C4: 25 cents halfway up (50 ms = 0.1 beat), 50 cents once held.
    CHECK (curveAt (curve, 0.1) == doctest::Approx (25.0f).epsilon (0.05));
    CHECK (curveAt (curve, 0.5) == doctest::Approx (50.0f).epsilon (0.02));

    // D4's bend runs from C4's pitch 50 ms before it: 25 ms before (beat 0.95) a quarter of the
    // way up, still over C4's flat line: +50 cents. Just after D4 starts, halfway: -100 from D4.
    CHECK (curveAt (curve, 0.95) == doctest::Approx (50.0f).epsilon (0.05));
    CHECK (curveAt (curve, 1.002) == doctest::Approx (-100.0f).epsilon (0.05));
    CHECK (std::abs (curveAt (curve, 1.5)) < 1.0f);

    // E4 after the rest: 70 cents, as the file has it. G4 after it: flat.
    CHECK (curveAt (curve, 3.5) == doctest::Approx (70.0f).epsilon (0.02));
    CHECK (std::abs (curveAt (curve, 4.5)) < 1.0f);

    // No bends: no curve, no warning.
    const auto plain = vocal::readUst (u8 ("[#SETTING]\nTempo=120\n[#0000]\nLength=480\nLyric=あ\nNoteNum=60\n[#TRACKEND]\n"), error);
    CHECK (plain.parts[0].pitchCurve.empty());
    CHECK (plain.warnings.isEmpty());

    // UTAU's older bends (Mode1) are left out, and it says so.
    const auto mode1 = vocal::readUst (u8 ("[#SETTING]\nTempo=120\n[#0000]\nLength=480\nLyric=あ\nNoteNum=60\nPitchBend=0,5,10\n[#TRACKEND]\n"), error);
    CHECK (mode1.parts[0].pitchCurve.empty());
    CHECK (mode1.warnings.joinIntoString (" ").contains ("Mode1"));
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

TEST_CASE ("Song import: a MIDI file's tracks: with lyrics a vocal part, without an instrument part (with its CCs and pitch bend), drums a drum part")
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
    vocal.addEvent (juce::MidiMessage::controllerEvent (1, 1, 50), 0); // a vocal part has no lanes
    file.addTrack (vocal);

    juce::MidiMessageSequence bass;
    bass.addEvent (juce::MidiMessage::controllerEvent (2, 1, 64), 0);       // mod wheel
    bass.addEvent (juce::MidiMessage::controllerEvent (2, 121, 0), 0);      // reset all controllers: not a lane
    bass.addEvent (juce::MidiMessage::noteOn (2, 40, (juce::uint8) 90), 0);
    bass.addEvent (juce::MidiMessage::controllerEvent (2, 64, 127), 48);    // sustain down, up
    bass.addEvent (juce::MidiMessage::controllerEvent (2, 64, 0), 144);
    bass.addEvent (juce::MidiMessage::pitchWheel (2, 12288), 96);           // bend up a quarter of the range
    bass.addEvent (juce::MidiMessage::controllerEvent (3, 1, 99), 0);       // another channel's: not this part's
    for (const auto& [cc, value] : { std::pair { 101, 0 }, std::pair { 100, 0 }, std::pair { 6, 12 }, std::pair { 38, 0 } })
        bass.addEvent (juce::MidiMessage::controllerEvent (2, cc, value), 0); // RPN 0: bend range 12 semitones
    bass.addEvent (juce::MidiMessage::noteOff (2, 40), 192);
    file.addTrack (bass);

    juce::MidiMessageSequence drums;
    drums.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), 0);
    drums.addEvent (juce::MidiMessage::noteOff (10, 36), 48);
    drums.addEvent (juce::MidiMessage::noteOn (10, 35, (juce::uint8) 100), 96); // General MIDI's other kick
    drums.addEvent (juce::MidiMessage::noteOff (10, 35), 144);
    drums.addEvent (juce::MidiMessage::noteOn (10, 56, (juce::uint8) 100), 192); // a cowbell: not in the kit
    drums.addEvent (juce::MidiMessage::noteOff (10, 56), 240);
    file.addTrack (drums);

    // As a type 0 file has it: drums and another instrument on one track.
    juce::MidiMessageSequence mixed;
    mixed.addEvent (juce::MidiMessage::textMetaEvent (3, "Everything"), 0);
    mixed.addEvent (juce::MidiMessage::noteOn (4, 60, (juce::uint8) 100), 0);
    mixed.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 100), 0);
    mixed.addEvent (juce::MidiMessage::noteOff (10, 38), 24);
    mixed.addEvent (juce::MidiMessage::noteOff (4, 60), 96);
    file.addTrack (mixed);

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

    REQUIRE (song.parts.size() == 5);
    CHECK (song.parts[0].name == "Melody");
    CHECK (song.parts[0].vocal);
    CHECK (song.parts[0].language == "ja");
    REQUIRE (song.parts[0].notes.size() == 3);
    CHECK (song.parts[0].notes[2].lyric == "ra");
    CHECK (song.parts[0].notes[1].start == doctest::Approx (1.0));
    CHECK_FALSE (song.parts[1].vocal);
    CHECK (song.parts[1].notes[0].length == doctest::Approx (2.0));

    CHECK (song.parts[0].controllers.empty());
    const auto& lanes = song.parts[1].controllers;
    CHECK (lanes.size() == 3);
    REQUIRE (lanes.count ("cc1") == 1);
    CHECK (lanes.at ("cc1") == std::vector<std::pair<double, int>> { { 0.0, 64 } });
    REQUIRE (lanes.count ("cc64") == 1);
    CHECK (lanes.at ("cc64") == std::vector<std::pair<double, int>> { { 0.5, 127 }, { 1.5, 0 } });
    REQUIRE (lanes.count ("pitchBend") == 1);
    CHECK (lanes.at ("pitchBend") == std::vector<std::pair<double, int>> { { 1.0, 4096 } });
    CHECK (lanes.count ("cc121") == 0);
    for (const auto* setUp : { "cc6", "cc38", "cc100", "cc101" })
        CHECK (lanes.count (setUp) == 0);
    CHECK (song.warnings.joinIntoString (" ").contains ("only channel 2's controllers"));
    CHECK (song.warnings.joinIntoString (" ").contains ("pitch-bend range of 12 semitones"));
    const auto& kit = song.parts[2];
    CHECK (kit.drums);
    CHECK_FALSE (kit.vocal);
    CHECK (kit.name == "Drums");
    REQUIRE (kit.notes.size() == 3);
    CHECK (kit.notes[0].pitch == 36);
    CHECK (kit.notes[1].pitch == 36);
    CHECK (kit.notes[2].pitch == 56);
    CHECK (song.warnings.joinIntoString (" ").contains ("1 drum note is outside"));

    CHECK (song.parts[3].name == "Everything");
    CHECK_FALSE (song.parts[3].drums);
    REQUIRE (song.parts[3].notes.size() == 1);
    CHECK (song.parts[3].notes[0].pitch == 60);
    CHECK (song.parts[3].notes[0].length == doctest::Approx (1.0));
    CHECK (song.parts[4].drums);
    REQUIRE (song.parts[4].notes.size() == 1);
    CHECK (song.parts[4].notes[0].pitch == 38);
}

TEST_CASE ("Song import: a MIDI file with its whole song on one track gives each channel a part")
{
    const auto play = [] (juce::MidiMessageSequence& s, int channel, int pitch, double at)
    {
        s.addEvent (juce::MidiMessage::noteOn (channel, pitch, (juce::uint8) 100), at);
        s.addEvent (juce::MidiMessage::noteOff (channel, pitch), at + 90);
    };
    const auto read = [] (const juce::MidiMessageSequence& s)
    {
        juce::MidiFile file;
        file.setTicksPerQuarterNote (96);
        file.addTrack (s);
        juce::String error;
        auto song = vocal::readMidiSong (file, error);
        CHECK (error.isEmpty());
        return song;
    };

    juce::MidiMessageSequence all;
    play (all, 1, 60, 0);
    play (all, 1, 64, 96);
    play (all, 3, 40, 0);
    play (all, 10, 36, 0);
    all.addEvent (juce::MidiMessage::controllerEvent (1, 64, 127), 0);
    all.addEvent (juce::MidiMessage::controllerEvent (3, 1, 50), 0);
    all.addEvent (juce::MidiMessage::pitchWheel (3, 12288), 48);

    auto song = read (all);
    REQUIRE (song.parts.size() == 3);
    CHECK (song.parts[0].name == "Channel 1");
    CHECK (song.parts[0].notes.size() == 2);
    CHECK (song.parts[0].controllers.size() == 1);
    CHECK (song.parts[0].controllers.count ("cc64") == 1);
    CHECK (song.parts[1].name == "Channel 3");
    REQUIRE (song.parts[1].notes.size() == 1);
    CHECK (song.parts[1].notes[0].pitch == 40);
    CHECK (song.parts[1].controllers.count ("cc1") == 1);
    CHECK (song.parts[1].controllers.count ("pitchBend") == 1); // its own, not only the busiest channel's
    CHECK (song.parts[2].drums);
    CHECK (song.warnings.isEmpty());

    // One instrument over several channels (MPE) stays one part.
    auto mpe = all;
    for (const auto& [cc, value] : { std::pair { 101, 0 }, std::pair { 100, 6 }, std::pair { 6, 15 } })
        mpe.addEvent (juce::MidiMessage::controllerEvent (1, cc, value), 0);
    song = read (mpe);
    REQUIRE (song.parts.size() == 2);
    CHECK (song.parts[0].notes.size() == 3);

    // A karaoke file's drums aren't sung.
    auto karaoke = all;
    karaoke.addEvent (juce::MidiMessage::textMetaEvent (5, "la"), 0);
    song = read (karaoke);
    REQUIRE (song.parts.size() == 2);
    CHECK (song.parts[0].vocal);
    CHECK (song.parts[0].notes.size() == 3);
    CHECK (song.parts[1].drums);
}

TEST_CASE ("Song import: a MIDI file is at 120 in 4/4 until it says otherwise")
{
    const auto read = [] (double tempoAt, double signatureAt)
    {
        juce::MidiMessageSequence s;
        s.addEvent (juce::MidiMessage::tempoMetaEvent (1000000), tempoAt); // 60 BPM
        s.addEvent (juce::MidiMessage::timeSignatureMetaEvent (3, 4), signatureAt);
        s.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
        s.addEvent (juce::MidiMessage::noteOff (1, 60), 90);
        juce::MidiFile file;
        file.setTicksPerQuarterNote (480);
        file.addTrack (s);
        juce::String error;
        return vocal::readMidiSong (file, error);
    };

    const auto later = read (4 * 480, 8 * 480);
    CHECK (later.tempos == std::vector<std::pair<double, double>> { { 0.0, 120.0 }, { 4.0, 60.0 } });
    CHECK (later.numerator == 4);
    REQUIRE (later.meters.size() == 1);
    CHECK (later.meters[0].bar == 3);

    const auto atStart = read (1, 0); // a tick late is still the start
    CHECK (atStart.tempos == std::vector<std::pair<double, double>> { { 0.0, 60.0 } });
    CHECK (atStart.numerator == 3);
    CHECK (atStart.meters.empty());
}

TEST_CASE ("Song import: time-signature changes stay where they are in the music when one can't be kept")
{
    using Meter = vocal::ImportedSong::Meter;
    const auto onBeat = [] (std::vector<Meter> meters, std::vector<Meter>& leftOut)
    {
        vocal::ImportedSong song; // 4/4
        song.meters = std::move (meters);
        return vocal::metersOnBeat (song, 4, 4, 16, leftOut);
    };

    // 6/8 at bar 3 is as long as 3/4; 3/4 at bar 5 comes two of those later.
    std::vector<Meter> leftOut;
    auto kept = onBeat ({ { 3, 6, 8 }, { 5, 4, 4 } }, leftOut);
    CHECK (leftOut.empty());
    REQUIRE (kept.size() == 2);
    CHECK ((kept[0].bar == 3 && kept[0].numerator == 3 && kept[0].denominator == 4));
    CHECK ((kept[1].bar == 5 && kept[1].numerator == 4));

    // 7/8 can't be, for 8 bars from bar 3: 28 quarter notes, 7 bars of 4/4. The 3/4 after it was at bar 11.
    kept = onBeat ({ { 3, 7, 8 }, { 11, 3, 4 } }, leftOut);
    REQUIRE (leftOut.size() == 1);
    CHECK (leftOut[0].numerator == 7);
    REQUIRE (kept.size() == 1);
    CHECK (kept[0].bar == 10);
    CHECK (kept[0].numerator == 3);

    // One bar of 7/8: what follows falls inside a bar.
    leftOut.clear();
    kept = onBeat ({ { 3, 7, 8 }, { 4, 3, 4 } }, leftOut);
    CHECK (kept.empty());
    CHECK (leftOut.size() == 2);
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

TEST_CASE ("Song import: time-signature changes from a USTX and a MIDI file, at their bars")
{
    // OpenUtau: 4/4, 3/4 from bar 5 (bar_position 4), 7/8 from bar 9 (another beat note).
    const auto ustx = u8 (R"(name: Meters
ustx_version: '0.6'
resolution: 480
time_signatures:
- bar_position: 0
  beat_per_bar: 4
  beat_unit: 4
- bar_position: 4
  beat_per_bar: 3
  beat_unit: 4
- bar_position: 8
  beat_per_bar: 7
  beat_unit: 8
tempos:
- position: 0
  bpm: 120
tracks: []
voice_parts: []
)");
    juce::String error;
    const auto fromUstx = vocal::readUstx (ustx, error); // (no notes: says so, the time signatures are read all the same)
    CHECK (fromUstx.numerator == 4);
    REQUIRE (fromUstx.meters.size() == 2);
    CHECK (fromUstx.meters[0].bar == 5);
    CHECK (fromUstx.meters[0].numerator == 3);
    CHECK (fromUstx.meters[1].bar == 9);
    CHECK (fromUstx.meters[1].denominator == 8);

    // MIDI: 4/4, then 3/4 at quarter note 16 (bar 5), then 5/4 at quarter note 25 (bar 8), and
    // one at quarter note 26 that doesn't start a bar.
    juce::MidiMessageSequence conductor;
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (3, 4), 16 * 480);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (5, 4), 25 * 480);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (2, 4), 26 * 480);
    juce::MidiMessageSequence notes;
    notes.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    notes.addEvent (juce::MidiMessage::noteOff (1, 60), 480);
    juce::MidiFile file;
    file.setTicksPerQuarterNote (480);
    file.addTrack (conductor);
    file.addTrack (notes);

    juce::String midiError;
    const auto fromMidi = vocal::readMidiSong (file, midiError);
    CHECK (midiError.isEmpty());
    CHECK (fromMidi.numerator == 4);
    REQUIRE (fromMidi.meters.size() == 2);
    CHECK (fromMidi.meters[0].bar == 5);
    CHECK (fromMidi.meters[0].numerator == 3);
    CHECK (fromMidi.meters[1].bar == 8);
    CHECK (fromMidi.meters[1].numerator == 5);
    CHECK (fromMidi.warnings.joinIntoString (" ").contains ("doesn't start a bar"));
}
