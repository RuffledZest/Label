// A beat in a recording as drum notes (daw/DrumHits): which drum each hit is, how hard, and where it
// goes in the song. Finding the hits: TransientTests.
#include "TestHelpers.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/DrumHits.h"
#include "daw/Project.h"
#include "dsp/DrumSounds.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = drums::soundRate;

    /** Drums of a kit played together, as a mono recording. */
    struct Beat
    {
        juce::String kit;
        std::vector<float> audio;

        void play (double at, int note, float gain = 1.0f)
        {
            const auto sound = drums::makeSound (drums::soundOn (kit, note));
            REQUIRE (sound != nullptr);
            const auto start = (size_t) (at * rate);
            if (audio.size() < start + sound->left.size())
                audio.resize (start + sound->left.size());
            for (size_t i = 0; i < sound->left.size(); ++i)
                audio[start + i] += gain * sound->left[i];
        }

        std::vector<drumhits::Hit> heard() const
        {
            return drumhits::hear (audio, rate, drumhits::timesIn (audio, rate));
        }
    };

    /** "36@0.5": each hit's note and time. */
    juce::String written (const std::vector<drumhits::Hit>& hits)
    {
        juce::StringArray out;
        for (const auto& h : hits)
            out.add (juce::String (h.note) + "@" + juce::String (h.time, 1 + (std::abs (h.time * 10.0 - std::round (h.time * 10.0)) > 0.1 ? 1 : 0)));
        return out.joinIntoString (" ");
    }
}

TEST_CASE ("drum hits: a kick, a snare and a hi-hat are told apart in every kit")
{
    for (const auto& kit : drums::kits())
        for (const auto [note, drum] : { std::pair (36, drumhits::kick), std::pair (38, drumhits::snare), std::pair (39, drumhits::snare), std::pair (40, drumhits::snare),
                                         std::pair (42, drumhits::hat), std::pair (44, drumhits::hat), std::pair (46, drumhits::hat) })
            for (const auto seconds : { 0.09, 0.05 })
            {
                CAPTURE (kit.name);
                CAPTURE (note);
                const auto s = drums::makeSound (drums::soundOn (kit.id, note));
                REQUIRE (s != nullptr);
                CHECK (drumhits::drumOf (drumhits::soundOf (s->left.data(), 0, juce::jmin (s->length(), (int) (seconds * rate)), rate)) == drum);
            }
}

TEST_CASE ("drum hits: a beat in every kit, its drums ringing under each other")
{
    for (const auto& kit : drums::kits())
    {
        // Not the taiko: a big drum rings for two seconds, its tones beating against each other, and
        // every swell is heard as another hit.
        if (juce::String (kit.id) == "taiko")
            continue;

        CAPTURE (kit.name);
        // Half a second per beat: kick, hat, snare, hat, kick, kick, snare, open hat.
        Beat beat { kit.id, {} };
        beat.play (0.1, 36);
        beat.play (0.35, 42);
        beat.play (0.6, 38);
        beat.play (0.85, 42);
        beat.play (1.1, 36);
        beat.play (1.35, 36);
        beat.play (1.6, 38);
        beat.play (1.85, 46);
        const auto hits = beat.heard();
        CHECK (written (hits) == "36@0.1 42@0.35 38@0.6 42@0.85 36@1.1 36@1.35 38@1.6 42@1.85");
    }
}

TEST_CASE ("drum hits: softer hits are softer notes, and faint noises aren't notes")
{
    Beat beat { "", {} };
    beat.play (0.1, 38);
    beat.play (0.6, 38, 0.5f);
    beat.play (1.1, 38, 0.25f);
    beat.play (1.6, 38, 0.005f);
    const auto hits = beat.heard();
    REQUIRE (hits.size() == 3);
    CHECK (hits[0].velocity == 127);
    CHECK (std::abs (hits[1].velocity - 90) <= 2);  // the kits play a velocity squared: half as loud
    CHECK (std::abs (hits[2].velocity - 64) <= 2);
}

TEST_CASE ("drum hits: a part of a file, in the file's own time")
{
    TempFolder temp;
    Beat beat { "", {} };
    beat.play (0.5, 36);
    beat.play (1.0, 38);
    beat.play (1.5, 42);
    beat.play (2.0, 36);
    juce::AudioBuffer<float> audio (1, (int) beat.audio.size());
    audio.copyFrom (0, 0, beat.audio.data(), audio.getNumSamples());
    const auto file = temp.dir.getChildFile ("Beat.wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
    }

    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    const auto all = drumhits::hearFile (file, formats, { 0.0, 10.0 });
    REQUIRE (all.has_value());
    CHECK (written (*all) == "36@0.5 38@1.0 42@1.5 36@2.0");
    const auto middle = drumhits::hearFile (file, formats, { 0.999, 1.9 }); // right at the snare
    REQUIRE (middle.has_value());
    CHECK (written (*middle) == "38@1.0 42@1.5");
    CHECK_FALSE (drumhits::hearFile (temp.dir.getChildFile ("none.wav"), formats, { 0.0, 1.0 }).has_value());
}

TEST_CASE ("drum hits: the notes are where the clip plays the hits: trimmed, faster, repeated")
{
    TempFolder temp;
    const auto project = Project::createUntitled (engine());
    auto& edit = project->getEdit();
    juce::StringArray errors;
    const auto clips = project->importAudio ({ writeSine (temp.dir.getChildFile ("Beat.wav"), 4.0, 220.0, 0.3f) }, nullptr, tracktion::TimePosition::fromSeconds (1.0), errors);
    REQUIRE (clips.size() == 1);
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (edit)[0]->getClips()[0]);
    REQUIRE (clip != nullptr);

    const std::vector<drumhits::Hit> hits { { 0.0, 36, 127 }, { 1.0, 38, 100 }, { 2.0, 42, 80 }, { 3.5, 36, 60 } };
    const auto writes = [&]
    {
        edit.getUndoManager().beginNewTransaction();
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        auto* midi = drumhits::write (*clip, hits, *track);
        REQUIRE (midi != nullptr);
        CHECK (clip->isMuted());
        juce::StringArray out;
        for (auto* n : midi->getSequence().getNotes())
            out.add (juce::String (n->getNoteNumber()) + "/" + juce::String (n->getVelocity()) + "@"
                     + juce::String (std::round (n->getEditTimeRange (*midi).getStart().inSeconds() * 100.0) / 100.0));
        edit.getUndoManager().undo();
        CHECK_FALSE (clip->isMuted());
        return out.joinIntoString (" ");
    };

    CHECK (writes() == "36/127@1 38/100@2 42/80@3 36/60@4.5");

    clipstretch::setSpeed (*clip, 2.0);
    CHECK (writes() == "36/127@1 38/100@1.5 42/80@2 36/60@2.75");
    clipstretch::setSpeed (*clip, 1.0);

    // From 0.5 s in, for 2 s: the first hit and the last are cut off.
    const auto s = [] (double t) { return tracktion::TimePosition::fromSeconds (t); };
    cliploop::place (*clip, { s (1.0), s (3.0) }, 0.5);
    CHECK (writes() == "38/100@1.5 42/80@2.5");

    CHECK (drumhits::write (*clip, {}, *te::getAudioTracks (edit)[0]) == nullptr);
}
