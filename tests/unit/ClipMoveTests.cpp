// Moving clips in a song whose tempo changes (engine/daw/ClipMove): notes and audio that follows the
// tempo keep their beats, other audio its seconds.
#include "TestHelpers.h"
#include "daw/ClipLoop.h"
#include "daw/ClipMove.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/Ripple.h"
#include "daw/Tempo.h"

using namespace label;
using namespace label::test;
using tracktion::TimeDuration;
using tracktion::TimePosition;

namespace
{
    /** 120 BPM for eight beats (4 s), then 60. */
    struct Song
    {
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Edit& edit = song->getEdit();
        te::AudioTrack* track = nullptr;

        Song()
        {
            track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            instruments::setKind (*track, "instrument");
            REQUIRE (tempo::add (edit, 8.0, 60.0).isEmpty());
        }

        /** Four quarter notes from 60 up, a bar at 120. */
        te::MidiClip* bar (double start)
        {
            auto clip = track->insertMIDIClip ("Bar", { TimePosition::fromSeconds (start), TimeDuration::fromSeconds (2.0) }, nullptr);
            REQUIRE (clip != nullptr);
            for (int i = 0; i < 4; ++i)
                clip->getSequence().addNote (60 + i, tracktion::BeatPosition::fromBeats (i), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            return clip.get();
        }
    };

    TimePosition at (double seconds)    { return TimePosition::fromSeconds (seconds); }

    /** "60@4.00 61@5.00": the notes that start inside the clip, and when. */
    juce::String heard (te::MidiClip& clip)
    {
        juce::StringArray out;
        const auto range = clip.getPosition().time;
        for (auto* n : clip.getSequence().getNotes())
        {
            const auto beat = clip.edit.tempoSequence.toBeats (range.getStart()) - clip.getOffsetInBeats() + tracktion::toDuration (n->getStartBeat());
            const auto time = clip.edit.tempoSequence.toTime (beat);
            if (time >= range.getStart() - TimeDuration::fromSeconds (1.0e-6) && time < range.getEnd() - TimeDuration::fromSeconds (1.0e-6))
                out.add (juce::String (n->getNoteNumber()) + "@" + juce::String (time.inSeconds(), 2));
        }
        return out.joinIntoString (" ");
    }
}

TEST_CASE ("move clips: notes keep their beats into another tempo and back")
{
    Song s;
    auto* clip = s.bar (0);
    CHECK (heard (*clip) == "60@0.00 61@0.50 62@1.00 63@1.50");

    clipmove::moveTo (*clip, at (4.0));
    CHECK (heard (*clip) == "60@4.00 61@5.00 62@6.00 63@7.00");
    CHECK (clip->getPosition().getEnd().inSeconds() == doctest::Approx (8.0));

    clipmove::moveTo (*clip, at (3.0)); // across the change: two beats either side
    CHECK (heard (*clip) == "60@3.00 61@3.50 62@4.00 63@5.00");

    clipmove::moveTo (*clip, at (0.0));
    CHECK (heard (*clip) == "60@0.00 61@0.50 62@1.00 63@1.50");
    CHECK (clip->getPosition().getEnd().inSeconds() == doctest::Approx (2.0));
}

TEST_CASE ("move clips: one trimmed at its start plays the same notes")
{
    Song s;
    auto* clip = s.bar (0);
    clip->setPosition ({ { at (0.5), at (2.0) }, TimeDuration::fromSeconds (0.5) }); // without the first note
    CHECK (heard (*clip) == "61@0.50 62@1.00 63@1.50");

    clipmove::moveTo (*clip, at (4.0));
    CHECK (heard (*clip) == "61@4.00 62@5.00 63@6.00");
}

TEST_CASE ("move clips: one that repeats keeps its passes")
{
    Song s;
    auto* clip = s.bar (0);
    cliploop::loopTo (*clip, at (4.0));
    cliploop::place (*clip, { at (0.5), at (4.0) }, 0.5); // from the second beat of a pass

    clipmove::moveTo (*clip, at (4.0));
    const auto loop = cliploop::loopOf (*clip);
    REQUIRE (loop.has_value());
    CHECK (loop->length == doctest::Approx (4.0));
    CHECK (loop->phase == doctest::Approx (1.0));
    CHECK (clip->getPosition().getEnd().inSeconds() == doctest::Approx (11.0)); // seven beats
}

TEST_CASE ("move clips: audio at its own speed lasts as long as it does")
{
    Song s;
    TempFolder temp;
    const auto file = temp.dir.getChildFile ("Tone.wav");
    juce::AudioBuffer<float> audio (1, 48000);
    audio.clear();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
    REQUIRE (writer != nullptr);
    REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
    writer.reset();

    auto clip = s.track->insertWaveClip ("Tone", file, { { at (0.0), at (0.75) }, TimeDuration::fromSeconds (0.25) }, false);
    REQUIRE (clip != nullptr);
    clip->setAutoTempo (false);
    clip->setPosition ({ { at (0.0), at (0.75) }, TimeDuration::fromSeconds (0.25) });

    clipmove::moveTo (*clip, at (6.0));
    CHECK (clip->getPosition().getEnd().inSeconds() == doctest::Approx (6.75));
    CHECK (clip->getPosition().getOffset().inSeconds() == doctest::Approx (0.25));
}

TEST_CASE ("move clips: ripple moves what follows by beats, and back to where it was")
{
    Song s;
    auto* first = s.bar (2.0);
    auto* second = s.bar (0.0);
    clipmove::moveTo (*second, at (4.0)); // right after the first, at 60

    ripple::openGaps ({ { s.track, 2.0, 4.0 } }, nullptr); // a bar goes in before both
    CHECK (heard (*first) == "60@4.00 61@5.00 62@6.00 63@7.00");
    CHECK (heard (*second) == "60@8.00 61@9.00 62@10.00 63@11.00"); // still right after it

    ripple::closeGaps ({ { s.track, 2.0, 4.0 } }, nullptr);
    CHECK (heard (*first) == "60@2.00 61@2.50 62@3.00 63@3.50");
    CHECK (heard (*second) == "60@4.00 61@5.00 62@6.00 63@7.00");
}
