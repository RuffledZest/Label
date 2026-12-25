// MIDI export (daw/MidiExport): the song's tempo map, time signature, instrument and vocal notes
// (with lyrics) as a type-1 MIDI file, checked by reading it back with Label's own song import
// (vocal/core/ScoreImport). Trimmed clips export what's heard; x/8 beats become quarter notes.
#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/MidiExport.h"
#include "daw/Markers.h"
#include "daw/Project.h"
#include "daw/Tempo.h"
#include "daw/Vocals.h"
#include "vocal/core/ScoreImport.h"

using namespace label;
using namespace label::test;

namespace
{
    te::AudioTrack& addTrack (te::Edit& edit, const char* kind, const char* name)
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        track->setName (name);
        instruments::setKind (*track, kind);
        if (juce::String (kind) == "instrument")
            instruments::appendUserPlugin (*track, instruments::create (edit, "keys"));
        else
            track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
        return *track;
    }

    te::MidiClip& addClip (te::AudioTrack& track, double fromBeat, double toBeat)
    {
        auto& tempos = track.edit.tempoSequence;
        auto clip = track.insertMIDIClip (track.getName(), { tempos.toTime (tracktion::BeatPosition::fromBeats (fromBeat)),
                                                             tempos.toTime (tracktion::BeatPosition::fromBeats (toBeat)) }, nullptr);
        REQUIRE (clip != nullptr);
        return *clip;
    }

    te::MidiNote* addNote (te::MidiClip& clip, int pitch, double start, double length, int velocity = 100)
    {
        return clip.getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (start), tracktion::BeatDuration::fromBeats (length), velocity, 0, nullptr);
    }

    vocal::ImportedSong roundTrip (te::Edit& edit)
    {
        juce::String error;
        const auto midi = midiexport::songToMidi (edit, error);
        REQUIRE (midi.has_value());
        juce::MemoryOutputStream out;
        REQUIRE (midi->writeTo (out, 1));
        juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
        juce::MidiFile read;
        REQUIRE (read.readFrom (in));
        auto song = vocal::readMidiSong (read, error);
        CHECK (error.isEmpty());
        return song;
    }
}

TEST_CASE ("MIDI export: tempo changes, instrument and vocal tracks with lyrics, read back by the importer")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 120.0);
    REQUIRE (tempo::add (edit, 8.0, 60.0).isEmpty());   // 60 BPM from bar 3

    auto& keys = addTrack (edit, "instrument", "Keys");
    auto& chords = addClip (keys, 0, 4);
    for (int pitch : { 60, 64, 67 })
        addNote (chords, pitch, 0, 2, 90);

    auto& vocal = addTrack (edit, "vocal", "Melody");
    auto& line = addClip (vocal, 8, 12);       // after the tempo change
    const char* lyrics[] = { "\xe3\x81\x95", "\xe3\x81\x8f", "\xe3\x82\x89" };   // さ く ら
    for (int i = 0; i < 3; ++i)
        vocals::setLyric (*addNote (line, 69 + i, i, 1), juce::String::fromUTF8 (lyrics[i]), nullptr);

    addTrack (edit, "instrument", "Empty");      // no notes: no MIDI track

    const auto read = roundTrip (edit);
    REQUIRE (read.tempos.size() == 2);
    CHECK (read.tempos[0].second == doctest::Approx (120.0));
    CHECK (read.tempos[1].first == doctest::Approx (8.0));
    CHECK (read.tempos[1].second == doctest::Approx (60.0));
    CHECK (read.hasTimeSignature);
    CHECK (read.numerator == 4);

    REQUIRE (read.parts.size() == 2);
    CHECK (read.parts[0].name == "Keys");
    CHECK_FALSE (read.parts[0].vocal);
    REQUIRE (read.parts[0].notes.size() == 3);
    CHECK (read.parts[0].notes[0].length == doctest::Approx (2.0));
    CHECK (read.parts[0].notes[0].velocity == 90);

    CHECK (read.parts[1].name == "Melody");
    CHECK (read.parts[1].vocal);
    REQUIRE (read.parts[1].notes.size() == 3);
    CHECK (read.parts[1].notes[0].start == doctest::Approx (8.0));
    CHECK (read.parts[1].notes[2].start == doctest::Approx (10.0));
    CHECK (read.parts[1].notes[1].lyric == juce::String::fromUTF8 (lyrics[1]));
}

TEST_CASE ("MIDI export: a trimmed clip exports what's heard; muted clips don't export; in 6/8 beats become quarter notes")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    edit.tempoSequence.getTimeSig (0)->numerator = 6;
    edit.tempoSequence.getTimeSig (0)->denominator = 8;
    tempo::setBpm (edit, 0, 120.0);

    auto& keys = addTrack (edit, "instrument", "Keys");
    auto& clip = addClip (keys, 0, 12);          // eighth-note beats
    addNote (clip, 60, 2, 2);                    // in: eighths 2-4 = quarters 1-2
    addNote (clip, 62, 20, 2);                   // past the clip's end: not heard

    auto& muted = addClip (keys, 12, 24);
    addNote (muted, 72, 0, 2);
    muted.setMuted (true);

    const auto read = roundTrip (edit);
    CHECK (read.numerator == 6);
    CHECK (read.denominator == 8);
    REQUIRE (read.parts.size() == 1);
    REQUIRE (read.parts[0].notes.size() == 1);
    CHECK (read.parts[0].notes[0].pitch == 60);
    CHECK (read.parts[0].notes[0].start == doctest::Approx (1.0));
    CHECK (read.parts[0].notes[0].length == doctest::Approx (1.0));
}

TEST_CASE ("MIDI export: drums go on channel 10 and come back as drums; the other tracks keep their channels")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    addNote (addClip (addTrack (edit, "instrument", "Keys"), 0, 4), 60, 0, 1);
    auto beat = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    beat->setName ("Beat");
    instruments::setKind (*beat, "instrument");
    instruments::appendUserPlugin (*beat, instruments::create (edit, "drums"));
    addNote (addClip (*beat, 0, 4), 38, 1, 0.25);
    addNote (addClip (addTrack (edit, "instrument", "Bass"), 0, 4), 40, 0, 1);

    juce::String error;
    const auto midi = midiexport::songToMidi (edit, error);
    REQUIRE (midi.has_value());
    std::vector<int> channels;
    for (int t = 1; t < midi->getNumTracks(); ++t)
        for (const auto* e : *midi->getTrack (t))
            if (e->message.isNoteOn())
                channels.push_back (e->message.getChannel());
    CHECK (channels == std::vector<int> { 1, 10, 2 });

    const auto read = roundTrip (edit);
    REQUIRE (read.parts.size() == 3);
    CHECK (read.parts[1].name == "Beat");
    CHECK (read.parts[1].drums);
    CHECK (read.parts[1].notes[0].pitch == 38);
    CHECK_FALSE (read.parts[2].drums);
}

TEST_CASE ("MIDI export: a song without notes says so")
{
    auto song = Project::createUntitled (engine());
    addTrack (song->getEdit(), "instrument", "Keys");

    juce::String error;
    CHECK_FALSE (midiexport::songToMidi (song->getEdit(), error).has_value());
    CHECK (error.contains ("no notes"));

    TempFolder temp;
    CHECK (midiexport::write (song->getEdit(), temp.dir.getChildFile ("song.mid")).failed());
}

TEST_CASE ("MIDI export: time-signature changes go in the conductor track, read back at their bars")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    REQUIRE (tempo::addMeter (edit, 3, 3).isEmpty());   // 3/4 from bar 3
    REQUIRE (tempo::addMeter (edit, 6, 5).isEmpty());   // 5/4 from bar 6

    auto& keys = addTrack (edit, "instrument", "Keys");
    addNote (addClip (keys, 0, 4), 60, 0, 1, 90);

    const auto read = roundTrip (edit);
    CHECK (read.numerator == 4);
    REQUIRE (read.meters.size() == 2);
    CHECK (read.meters[0].bar == 3);
    CHECK (read.meters[0].numerator == 3);
    CHECK (read.meters[1].bar == 6);
    CHECK (read.meters[1].numerator == 5);
}

TEST_CASE ("MIDI export: markers become marker events on the conductor track")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    CHECK (tempo::setMeter (edit, 0, 6, 8).isEmpty());   // a beat is an eighth: beat 12 is 6 quarters
    CHECK (markers::add (edit, 12.0, "Chorus", {}).isEmpty());
    addNote (addClip (addTrack (edit, "instrument", "Keys"), 0, 4), 60, 0, 1);

    juce::String error;
    const auto midi = midiexport::songToMidi (edit, error);
    REQUIRE (midi.has_value());
    const auto* conductor = midi->getTrack (0);
    REQUIRE (conductor != nullptr);

    int found = 0;
    for (const auto* e : *conductor)
        if (e->message.isMetaEvent() && e->message.getMetaEventType() == 6)
        {
            ++found;
            CHECK (e->message.getTextFromTextMetaEvent() == "Chorus");
            CHECK (e->message.getTimeStamp() == doctest::Approx (6.0 * midiexport::ticksPerQuarterNote));
        }
    CHECK (found == 1);
}

TEST_CASE ("MIDI export: controller lanes go with the notes; a trimmed clip starts with the value in effect")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 120.0); // 4/4: a beat is a quarter note, half a second

    auto& keys = addTrack (edit, "instrument", "Keys");
    auto& first = addClip (keys, 0, 8);
    addNote (first, 60, 0, 1);
    auto& seq = first.getSequence();
    seq.addControllerEvent (tracktion::BeatPosition::fromBeats (0.0), 1, 10 << 7, nullptr);
    seq.addControllerEvent (tracktion::BeatPosition::fromBeats (2.0), 1, 100 << 7, nullptr);
    seq.addControllerEvent (tracktion::BeatPosition::fromBeats (9.0), 1, 50 << 7, nullptr);       // past the end: not heard
    seq.addControllerEvent (tracktion::BeatPosition::fromBeats (1.0), te::MidiControllerEvent::pitchWheelType, 8192 - 4096, nullptr);
    seq.addControllerEvent (tracktion::BeatPosition::fromBeats (0.0), te::MidiControllerEvent::programChangeType, 3 << 7, nullptr); // no lane: not exported

    // Trimmed by 2 beats: its CC at content beat 1 is before what's heard, so it's sent at the start.
    auto& second = addClip (keys, 8, 16);
    second.setOffset (tracktion::TimeDuration::fromSeconds (1.0));
    addNote (second, 62, 2, 1);
    second.getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (1.0), 11, 30 << 7, nullptr);
    second.getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (3.0), 11, 70 << 7, nullptr);

    juce::String error;
    const auto midi = midiexport::songToMidi (edit, error);
    REQUIRE (midi.has_value());
    const auto perQuarter = (double) midi->getTimeFormat();
    juce::StringArray events;
    for (int t = 0; t < midi->getNumTracks(); ++t)
        for (auto* e : *midi->getTrack (t))
        {
            const auto beat = juce::String (e->message.getTimeStamp() / perQuarter, 2);
            if (e->message.isController())
                events.add ("cc" + juce::String (e->message.getControllerNumber()) + "=" + juce::String (e->message.getControllerValue()) + "@" + beat);
            else if (e->message.isPitchWheel())
                events.add ("bend=" + juce::String (e->message.getPitchWheelValue() - 8192) + "@" + beat);
            else if (e->message.isProgramChange())
                events.add ("program@" + beat);
        }

    CHECK (events.joinIntoString (" ") == "cc1=10@0.00 bend=-4096@1.00 cc1=100@2.00 cc11=30@8.00 cc11=70@9.00");
}

TEST_CASE ("MIDI export: an event right at a trimmed clip's start wins over the one before it, and comes before its notes")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 120.0);

    auto& keys = addTrack (edit, "instrument", "Keys");
    auto& clip = addClip (keys, 0, 8);
    clip.setOffset (tracktion::TimeDuration::fromSeconds (1.0)); // trimmed by 2 beats
    addNote (clip, 60, 2, 1);                                    // starts right where the clip does
    clip.getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (0.0), 1, 0, nullptr);
    clip.getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (2.0), 1, 127 << 7, nullptr);

    juce::String error;
    const auto midi = midiexport::songToMidi (edit, error);
    REQUIRE (midi.has_value());
    juce::StringArray order;
    for (int t = 0; t < midi->getNumTracks(); ++t)
        for (auto* e : *midi->getTrack (t))
            if (e->message.isController())
                order.add ("cc" + juce::String (e->message.getControllerNumber()) + "=" + juce::String (e->message.getControllerValue()));
            else if (e->message.isNoteOn())
                order.add ("on");

    CHECK (order.joinIntoString (" ") == "cc1=127 on");
}

TEST_CASE ("MIDI export: a gliding tempo as the steps Label plays it in")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    tempo::setBpm (edit, 0, 120.0);
    REQUIRE (tempo::add (edit, 4.0, 60.0).isEmpty());
    REQUIRE (tempo::setRamp (edit, 0, true).isEmpty());
    auto& keys = addTrack (edit, "instrument", "Keys");
    addNote (addClip (keys, 0, 8), 60, 0, 1);

    const auto read = roundTrip (edit);
    REQUIRE (read.tempos.size() == 17); // four a beat, then 60
    CHECK (read.tempos[8].first == doctest::Approx (2.0));
    CHECK (read.tempos[8].second == doctest::Approx (90.0).epsilon (0.001));
    CHECK (read.tempos[16].second == doctest::Approx (60.0));
}
