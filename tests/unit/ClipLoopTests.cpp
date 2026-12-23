// Clips that repeat (engine/daw/ClipLoop): what is heard in each pass, trimming, cutting and
// separating them, and that songs, MIDI files and recordings know about it.
#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/ClipJoin.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/MidiExport.h"
#include "daw/MidiTakes.h"
#include "daw/Project.h"
#include "daw/PlainAudio.h"
#include "daw/ProjectFormat.h"
#include "daw/Sections.h"
#include "daw/Takes.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;
using tracktion::TimeDuration;
using tracktion::TimePosition;

namespace
{
    constexpr double rate = 48000.0;

    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Edit& edit = song->getEdit();
        te::AudioTrack* track = nullptr;

        explicit Song (const char* kind)
        {
            track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            instruments::setKind (*track, kind);
        }

        /** Four quarter seconds of a tone, at 0.1, 0.2, 0.3 and 0.4. */
        juce::File steps()
        {
            const auto file = temp.dir.getChildFile ("Steps.wav");
            juce::AudioBuffer<float> audio (1, (int) rate);
            for (int i = 0; i < audio.getNumSamples(); ++i)
                audio.setSample (0, i, 0.1f * (float) (1 + i / 12000) * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate));
            std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
            auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
            REQUIRE (writer != nullptr);
            REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
            return file;
        }

        te::WaveAudioClip* audio (const juce::File& file, double start, double length, double offset = 0)
        {
            const tracktion::TimeRange range (TimePosition::fromSeconds (start), TimeDuration::fromSeconds (length));
            auto clip = track->insertWaveClip ("Steps", file, { range, TimeDuration::fromSeconds (offset) }, false);
            REQUIRE (clip != nullptr);
            playAsRecorded (*clip, range, TimeDuration::fromSeconds (offset));
            return clip.get();
        }

        /** Two beats: a C, and an E on the second beat. At 120, a second. */
        te::MidiClip* midi (double start = 0)
        {
            auto clip = track->insertMIDIClip ("Part", { TimePosition::fromSeconds (start), TimeDuration::fromSeconds (1.0) }, nullptr);
            REQUIRE (clip != nullptr);
            add (*clip, 60, 0.0, 0.5);
            add (*clip, 64, 1.0, 2.0); // longer than the clip
            return clip.get();
        }

        static void add (te::MidiClip& clip, int pitch, double start, double length)
        {
            clip.getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (start), tracktion::BeatDuration::fromBeats (length), 100, 0, nullptr);
        }

        juce::AudioBuffer<float> render()
        {
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.sampleRate = rate;
            settings.tailSeconds = 0;
            Exporter exporter;
            bool done = false;
            juce::File written;
            const auto out = temp.dir.getNonexistentChildFile ("out", ".wav");
            exporter.start (edit, settings, out, [] (float) {}, [&] (juce::Result r, juce::File f)
            {
                CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
                written = f;
                done = true;
            });
            REQUIRE (waitFor ([&] { return done; }, 60000));
            return readAudio (written);
        }
    };

    /** The level around each of these times, in tenths: "2 3 2". */
    juce::String levels (const juce::AudioBuffer<float>& a, std::initializer_list<double> times)
    {
        juce::StringArray out;
        for (const auto t : times)
        {
            const auto from = (int) ((t - 0.02) * rate);
            out.add (juce::String (from + 1920 <= a.getNumSamples() ? juce::roundToInt (10.0f * a.getMagnitude (0, from, 1920)) : -1));
        }
        return out.joinIntoString (" ");
    }

    /** What a MIDI clip plays: pitch@start-end in seconds. */
    juce::String heard (te::Clip& clip)
    {
        auto& midi = dynamic_cast<te::MidiClip&> (clip);
        juce::StringArray out;
        std::vector<std::pair<double, juce::String>> notes;
        for (auto* n : midi.getSequenceLooped().getNotes())
        {
            const auto range = cliploop::loopedNoteTime (*n, midi).getIntersectionWith (midi.getPosition().time);
            if (range.getLength().inSeconds() > 0.001)
                notes.push_back ({ range.getStart().inSeconds(), juce::String (n->getNoteNumber()) + "@" + juce::String (range.getStart().inSeconds(), 2) + "-" + juce::String (range.getEnd().inSeconds(), 2) });
        }
        std::sort (notes.begin(), notes.end());
        for (const auto& [at, text] : notes)
            out.add (text);
        return out.joinIntoString (" ");
    }

    void setLength (te::Clip& clip, double seconds)
    {
        cliploop::loopTo (clip, clip.getPosition().getStart() + TimeDuration::fromSeconds (seconds));
    }

    double lengthOf (const te::Clip& c)     { return c.getPosition().getLength().inSeconds(); }
    double offsetOf (const te::Clip& c)     { return c.getPosition().getOffset().inSeconds(); }
}

TEST_CASE ("repeat: an audio clip goes round the part it plays, and stops being one that repeats")
{
    Song s ("audio");
    auto* clip = s.audio (s.steps(), 0, 0.5, 0.25);
    setLength (*clip, 1.75);
    REQUIRE (cliploop::loops (*clip));
    CHECK (cliploop::loopOf (*clip)->start == doctest::Approx (0.25));
    CHECK (cliploop::loopOf (*clip)->length == doctest::Approx (0.5));
    CHECK (levels (s.render(), { 0.12, 0.37, 0.62, 0.87, 1.12, 1.37, 1.62 }) == "2 3 2 3 2 3 2");
    CHECK (clipedits::peakDb (*clip).value_or (0) == doctest::Approx (juce::Decibels::gainToDecibels (0.3)).epsilon (0.01));

    SUBCASE ("ended within its first pass it plays once, and what it plays is what repeats next")
    {
        setLength (*clip, 0.25);
        CHECK_FALSE (cliploop::loops (*clip));
        CHECK (offsetOf (*clip) == doctest::Approx (0.25));
        setLength (*clip, 1.0);
        CHECK (levels (s.render(), { 0.12, 0.37, 0.62, 0.87 }) == "2 2 2 2");
    }

    SUBCASE ("stopped, it is one pass")
    {
        cliploop::stop (*clip);
        CHECK (lengthOf (*clip) == doctest::Approx (0.5));
        CHECK (levels (s.render(), { 0.12, 0.37 }) == "2 3");
    }

    SUBCASE ("cut in a pass, both parts play on; its start trimmed, too")
    {
        auto* right = s.track->splitClip (*clip, TimePosition::fromSeconds (0.75));
        REQUIRE (right != nullptr);
        cliploop::tidy (*clip);
        cliploop::tidy (*right);
        CHECK (cliploop::loopOf (*right)->phase == doctest::Approx (0.25));
        CHECK (levels (s.render(), { 0.12, 0.37, 0.62, 0.87, 1.12, 1.37, 1.62 }) == "2 3 2 3 2 3 2");

        // Pulled to the left, past its pass's start: it goes round to the end of one.
        clip->removeFromParent();
        cliploop::place (*right, { TimePosition::fromSeconds (0.25), TimePosition::fromSeconds (1.75) }, -0.25);
        CHECK (levels (s.render(), { 0.37, 0.62, 0.87, 1.12 }) == "3 2 3 2");
    }

    SUBCASE ("separated, each repeat is a clip and it sounds the same")
    {
        const auto pieces = cliploop::separate (*clip, nullptr);
        REQUIRE (pieces.size() == 4);
        for (auto* p : pieces)
        {
            CHECK_FALSE (cliploop::loops (*p));
            CHECK (offsetOf (*p) == doctest::Approx (0.25));
        }
        CHECK (lengthOf (*pieces.getLast()) == doctest::Approx (0.25));
        CHECK (levels (s.render(), { 0.12, 0.37, 0.62, 0.87, 1.12, 1.37, 1.62 }) == "2 3 2 3 2 3 2");
    }

    SUBCASE ("undone in one step")
    {
        auto& um = s.edit.getUndoManager();
        um.beginNewTransaction ("Stop");
        cliploop::stop (*clip);
        um.undo();
        CHECK (cliploop::loops (*clip));
        CHECK (lengthOf (*clip) == doctest::Approx (1.75));
        CHECK (offsetOf (*clip) == doctest::Approx (0.0));
    }
}

TEST_CASE ("repeat: audio with a speed of its own, reversed, and following the tempo")
{
    Song s ("audio");
    auto* clip = s.audio (s.steps(), 0, 0.5, 0.25);

    SUBCASE ("at half speed")
    {
        REQUIRE (clipstretch::setSpeed (*clip, 0.5).isEmpty()); // now a second long
        setLength (*clip, 3.0);
        CHECK (cliploop::loopOf (*clip)->length == doctest::Approx (1.0));
        CHECK (levels (s.render(), { 0.25, 0.75, 1.25, 1.75, 2.25, 2.75 }) == "2 3 2 3 2 3");
    }

    SUBCASE ("reversed")
    {
        clip->setIsReversed (true);
        setLength (*clip, 1.5);
        // Tracktion plays a reversed copy of the file, made in the background.
        juce::String heardLevels;
        waitFor ([&]
        {
            heardLevels = levels (s.render(), { 0.12, 0.37, 0.62, 0.87, 1.12, 1.37 });
            return ! heardLevels.startsWith ("0");
        }, 20000);
        CHECK (heardLevels == "3 2 3 2 3 2");
    }

    SUBCASE ("following the tempo: its passes keep to the beats when the tempo changes")
    {
        REQUIRE (cliptempo::setFollows (*clip, true, 120.0).isEmpty());
        setLength (*clip, 1.5);
        CHECK (cliploop::inBeats (*clip));
        CHECK (cliploop::loopOf (*clip)->length == doctest::Approx (1.0));
        CHECK (levels (s.render(), { 0.12, 0.37, 0.62, 0.87, 1.12, 1.37 }) == "2 3 2 3 2 3");
        tempo::setBpm (s.edit, 0, 60.0);
        CHECK (lengthOf (*clip) == doctest::Approx (3.0));
        CHECK (levels (s.render(), { 0.25, 0.75, 1.25, 1.75, 2.25, 2.75 }) == "2 3 2 3 2 3");
    }
}

TEST_CASE ("repeat: stretched, each pass starts on its beat and a held sound goes on through it")
{
    Song s ("audio");
    const auto file = s.temp.dir.getChildFile ("Loop.wav");
    juce::AudioBuffer<float> audio (1, (int) (2 * rate)); // four beats at 120: a click on each, or a tone

    const auto write = [&]
    {
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
    };

    // The same stretch two ways: following the song's tempo (127.3), and a speed of its own.
    bool follows = false, trimmed = false; // trimmed: from its second beat on
    const auto speed = 127.3 / 120.0;
    const auto pass = 2.0 / speed;

    const auto repeated = [&]
    {
        write();
        auto* clip = s.audio (file, 0, 2.0);
        if (follows)
        {
            REQUIRE (cliptempo::setFollows (*clip, true, 120.0).isEmpty());
            tempo::setBpm (s.edit, 0, 127.3);
        }
        else
            REQUIRE (clipstretch::setSpeed (*clip, speed).isEmpty());
        CHECK (lengthOf (*clip) == doctest::Approx (pass).epsilon (0.001));
        setLength (*clip, 4 * pass);
        if (trimmed)
            cliploop::place (*clip, { tracktion::TimePosition::fromSeconds (pass / 4), tracktion::TimePosition::fromSeconds (4 * pass) }, pass / 4);
        REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (s.edit); }, 20000));
        return s.render();
    };

    SUBCASE ("clicks")
    {
        SUBCASE ("following the tempo") { follows = true; }
        SUBCASE ("at a speed of its own") {}
        SUBCASE ("from its second beat") { trimmed = true; }

        audio.clear();
        for (int beat = 0; beat < 4; ++beat)
            for (int i = 0; i < 48; ++i)
                audio.setSample (0, beat * 24000 + i, 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / rate));

        const auto out = repeated();
        const int first = trimmed ? 1 : 0;
        int found = 0;
        double worst = 0;
        for (int i = 0; i < out.getNumSamples(); ++i)
            if (std::abs (out.getSample (0, i)) > 0.3f)
            {
                worst = juce::jmax (worst, std::abs (i / rate - (first + found) * pass / 4));
                ++found;
                i += (int) (0.1 * rate);
            }
        CHECK (found == 16 - first);
        CHECK (worst < 0.004);
    }

    SUBCASE ("a tone")
    {
        SUBCASE ("following the tempo") { follows = true; }
        SUBCASE ("at a speed of its own") {}

        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate)); // whole periods

        const auto out = repeated();
        for (int seam = 1; seam < 4; ++seam)
        {
            float quietest = 1;
            for (double t = seam * pass - 0.15; t < seam * pass + 0.15; t += 0.005)
                quietest = juce::jmin (quietest, out.getRMSLevel (0, (int) (t * rate), 480));
            CAPTURE (seam);
            CHECK (juce::Decibels::gainToDecibels (quietest / 0.3536f) > -1.5f);
        }
    }
}

TEST_CASE ("repeat: a MIDI clip's notes in each pass, cut where the pass ends")
{
    Song s ("instrument");
    auto* clip = s.midi (1.0);
    setLength (*clip, 2.5);
    REQUIRE (cliploop::loops (*clip));
    const juce::String all = "60@1.00-1.25 64@1.50-2.00 60@2.00-2.25 64@2.50-3.00 60@3.00-3.25";
    CHECK (heard (*clip) == all);

    SUBCASE ("trimmed at its start")
    {
        clip->setPosition ({ { TimePosition::fromSeconds (2.5), TimePosition::fromSeconds (3.5) }, TimeDuration::fromSeconds (1.5) });
        cliploop::tidy (*clip);
        CHECK (cliploop::loopOf (*clip)->phase == doctest::Approx (1.0)); // beats
        CHECK (heard (*clip) == "64@2.50-3.00 60@3.00-3.25");
    }

    SUBCASE ("separated")
    {
        juce::StringArray each;
        for (auto* p : cliploop::separate (*clip, nullptr))
        {
            CHECK_FALSE (cliploop::loops (*p));
            each.add (heard (*p));
        }
        CHECK (each.size() == 3);
        CHECK (each.joinIntoString (" ") == all);
    }

    SUBCASE ("the piece of it that is trimmed off stays out")
    {
        clip->getSequence().addControllerEvent (tracktion::BeatPosition::fromBeats (1.5), 1, 100 << 7, nullptr);
        cliploop::stop (*clip);
        clip->setPosition ({ { TimePosition::fromSeconds (1.5), TimePosition::fromSeconds (2.0) }, TimeDuration::fromSeconds (0.5) });
        setLength (*clip, 1.0);
        CHECK (heard (*clip) == "64@1.50-2.00 64@2.00-2.50");
        const auto wheel = clip->getSequenceLooped().getControllerEvents();
        REQUIRE (wheel.size() == 2);
        CHECK (cliploop::loopedEventTime (*wheel[0], *clip).inSeconds() == doctest::Approx (1.75));
        CHECK (cliploop::loopedEventTime (*wheel[1], *clip).inSeconds() == doctest::Approx (2.25));

        // And in a MIDI file of the song.
        const auto file = s.temp.dir.getChildFile ("part.mid");
        REQUIRE (midiexport::write (s.edit, file).wasOk());
        juce::MidiFile midi;
        juce::FileInputStream in (file);
        REQUIRE (midi.readFrom (in));
        int notesOn = 0;
        for (int i = 0; i < midi.getNumTracks(); ++i)
            for (auto* e : *midi.getTrack (i))
                notesOn += e->message.isNoteOn() ? 1 : 0;
        CHECK (notesOn == 2);
    }

    SUBCASE ("a section cut out of the song")
    {
        REQUIRE (sections::removeSpan (s.edit, { 4.0, 5.0 }).isEmpty()); // 2.0 to 2.5 s
        juce::StringArray each;
        for (auto* c : s.track->getClips())
            each.add (heard (*c));
        each.sort (false);
        CHECK (each.joinIntoString (" | ") == "60@1.00-1.25 64@1.50-2.00 | 64@2.00-2.50 60@2.50-2.75");
    }
}

TEST_CASE ("repeat: saved with the song, a missing file's too; older songs open as they were")
{
    Song s ("audio");
    auto* clip = s.audio (s.steps(), 0, 0.5, 0.25);
    setLength (*clip, 1.75);
    clip->setPosition ({ { TimePosition::fromSeconds (0.25), TimePosition::fromSeconds (1.75) }, TimeDuration::fromSeconds (0.25) });

    auto midiTrack = s.edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (s.edit), nullptr);
    instruments::setKind (*midiTrack, "instrument");
    s.track = midiTrack.get();
    auto* part = s.midi();
    setLength (*part, 3.0);

    auto json = format::write (s.edit, s.temp.dir);
    CHECK ((double) json["tracks"][0]["clips"][0]["loop"]["phase"] == doctest::Approx (0.25));
    CHECK ((double) json["tracks"][1]["clips"][0]["loop"]["length"] == doctest::Approx (2.0));

    for (const bool missing : { false, true })
    {
        CAPTURE (missing);
        if (missing)
            s.temp.dir.getChildFile ("Steps.wav").deleteFile();
        auto copy = Project::createUntitled (engine());
        juce::StringArray warnings;
        REQUIRE (format::read (json, copy->getEdit(), s.temp.dir, warnings).wasOk());
        CHECK (juce::JSON::toString (format::write (copy->getEdit(), s.temp.dir)["tracks"]) == juce::JSON::toString (json["tracks"]));
        CHECK (heard (*te::getAudioTracks (copy->getEdit())[1]->getClips().getFirst()) == heard (*part));
    }

    // Nonsense in a damaged file: the clip plays once.
    json["tracks"][0]["clips"][0]["loop"].getDynamicObject()->setProperty ("length", -4.0);
    auto damaged = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, damaged->getEdit(), s.temp.dir, warnings).wasOk());
    CHECK_FALSE (cliploop::loops (*te::getAudioTracks (damaged->getEdit())[0]->getClips().getFirst()));
}

TEST_CASE ("repeat: what a clip that repeats can't do says why, and what is recorded over it stays apart")
{
    SUBCASE ("joining")
    {
        Song s ("instrument");
        auto *a = s.midi(), *b = s.midi (3.0);
        setLength (*a, 2.0);
        CHECK (clipjoin::problemWith ({ a, b }).contains ("Separate Repeats"));
        cliploop::separate (*a, nullptr);
        CHECK (clipjoin::problemWith ({ a, b }).isEmpty());
    }

    SUBCASE ("a vocal clip")
    {
        Song s ("vocal");
        CHECK (cliploop::problemWith (*s.midi()).contains ("Vocal"));
    }

    SUBCASE ("MIDI recorded over it gets a clip of its own")
    {
        Song s ("instrument");
        auto* clip = s.midi();
        setLength (*clip, 4.0);
        juce::MidiMessageSequence played;
        played.addEvent (juce::MidiMessage::noteOn (1, 72, 1.0f), 1.5);
        played.addEvent (juce::MidiMessage::noteOff (1, 72), 1.8);
        CHECK_FALSE (s.track->mergeInMidiSequence (played, TimePosition(), nullptr, te::MidiList::NoteAutomationType::none));
        CHECK (clip->getSequence().getNumNotes() == 2);
    }

    SUBCASE ("MIDI takes recorded over the middle of it: what is left goes on as it was")
    {
        Song s ("instrument");
        auto* clip = s.midi();
        setLength (*clip, 5.0);
        const auto before = heard (*clip);
        CHECK (before == "60@0.00-0.25 64@0.50-1.00 60@1.00-1.25 64@1.50-2.00 60@2.00-2.25 64@2.50-3.00 60@3.00-3.25 64@3.50-4.00 60@4.00-4.25 64@4.50-5.00");
        auto fresh = s.track->insertMIDIClip ("New", { TimePosition::fromSeconds (1.5), TimeDuration::fromSeconds (1.0) }, nullptr);
        Song::add (*fresh, 72, 0.0, 1.0);
        miditakes::fromRecording (*fresh, nullptr);
        CHECK (miditakes::count (*fresh) == 2);
        juce::StringArray each;
        for (auto* c : s.track->getClips())
            if (c != fresh.get())
                each.add (heard (*c));
        each.sort (false);
        CHECK (each.joinIntoString (" | ") == "60@0.00-0.25 64@0.50-1.00 60@1.00-1.25 | 64@2.50-3.00 60@3.00-3.25 64@3.50-4.00 60@4.00-4.25 64@4.50-5.00");
        CHECK (miditakes::select (*fresh, 0, nullptr));
        CHECK (heard (*fresh) == "64@1.50-2.00 60@2.00-2.25"); // the old take: what the repeats played there
    }

    SUBCASE ("audio recorded over it: its repeats become takes that play around it")
    {
        Song s ("audio");
        const auto file = s.steps();
        auto* clip = s.audio (file, 0, 0.5, 0.25);
        setLength (*clip, 1.5);
        auto* fresh = s.audio (file, 0.6, 0.2, 0.75);
        REQUIRE (takes::addRecording (*s.track, *fresh, nullptr).isNotEmpty());
        CHECK (levels (s.render(), { 0.12, 0.37, 0.7, 1.12, 1.37 }) == "2 3 4 2 3");
    }
}

TEST_CASE ("repeat: a MIDI file has every pass")
{
    Song s ("instrument");
    setLength (*s.midi(), 3.0);
    const auto file = s.temp.dir.getChildFile ("Song.mid");
    REQUIRE (midiexport::write (s.edit, file).wasOk());
    juce::FileInputStream in (file);
    juce::MidiFile midi;
    REQUIRE (midi.readFrom (in));
    int notes = 0;
    for (int t = 0; t < midi.getNumTracks(); ++t)
        for (auto* e : *midi.getTrack (t))
            notes += e->message.isNoteOn() ? 1 : 0;
    CHECK (notes == 6);
}
