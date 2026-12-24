// A loop sliced onto drum pads (engine/daw/Slices): where it is cut, that the pads together sound
// as the loop did, and what happens to clips that are trimmed, repeat or follow the tempo.
#include "TestHelpers.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/DrumFiles.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/Slices.h"
#include "daw/Tempo.h"
#include "daw/Transients.h"
#include "dsp/DrumSampler.h"

using namespace label;
using namespace label::test;
using tracktion::TimeDuration;
using tracktion::TimePosition;

namespace
{
    constexpr double rate = 48000.0;

    /** Two seconds with a hit every half second, each its own note that rings into the next. */
    juce::File writeLoop (const juce::File& file, double silence = 0.0)
    {
        juce::AudioBuffer<float> audio (2, (int) (2.0 * rate));
        audio.clear();
        for (int hit = 0; hit < 4; ++hit)
            for (int i = 0; i < (int) (0.5 * rate); ++i)
            {
                const auto t = i / rate;
                const auto at = (int) ((silence + 0.5 * hit) * rate) + i;
                if (at < audio.getNumSamples())
                    for (int ch = 0; ch < 2; ++ch)
                        audio.setSample (ch, at, (float) (0.5 * std::exp (-5.0 * t) * std::sin (juce::MathConstants<double>::twoPi * (300.0 + 200.0 * hit) * t)));
            }
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()));
        return file;
    }

    struct LoopSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Edit& edit = song->getEdit();
        te::WaveAudioClip* clip = nullptr;
        juce::File file;

        LoopSong (double start, double length, double offset = 0.0, double silence = 0.0)
        {
            file = writeLoop (temp.dir.getChildFile ("Loop.wav"), silence);
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            instruments::setKind (*track, "audio");
            const tracktion::TimeRange range (TimePosition::fromSeconds (start), TimeDuration::fromSeconds (length));
            auto added = track->insertWaveClip ("Loop", file, { range, TimeDuration::fromSeconds (offset) }, false);
            REQUIRE (added != nullptr);
            playAsRecorded (*added, range, TimeDuration::fromSeconds (offset));
            clip = added.get();
        }

        te::MidiClip* slice()
        {
            auto& formats = engine().getAudioFileFormatManager().readFormatManager;
            const auto hits = transients::listen (file, formats);
            REQUIRE (hits.read);
            CHECK (slices::problemWith (*clip).isEmpty());
            const auto cuts = slices::cutFile (slices::fileOf (*clip), formats, slices::playedPart (*clip), hits.times);
            REQUIRE (cuts.has_value());
            edit.getUndoManager().beginNewTransaction();
            auto* midi = slices::toPads (*clip, drumfiles::bringIn (file, song->getBundle()), *cuts, juce::Colours::red);
            REQUIRE (midi != nullptr);
            return midi;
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
            exporter.start (edit, settings, temp.dir.getNonexistentChildFile ("out", ".wav"), [] (float) {}, [&] (juce::Result r, juce::File f)
            {
                CHECK_MESSAGE (r.wasOk(), r.getErrorMessage());
                written = f;
                done = true;
            });
            REQUIRE (waitFor ([&] { return done; }, 60000));
            return readAudio (written);
        }
    };

    /** "36@0 37@0.5": each note and the second it starts at in the song. */
    juce::String notesOf (te::MidiClip& clip)
    {
        juce::StringArray out;
        for (auto* n : clip.getSequence().getNotes())
            out.add (juce::String (n->getNoteNumber()) + "@" + juce::String (std::round (n->getEditTimeRange (clip).getStart().inSeconds() * 20.0) / 20.0));
        out.sort (true);
        return out.joinIntoString (" ");
    }

    /** The largest difference between two renders over a time. */
    float difference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, double from, double to)
    {
        float most = 0;
        for (int i = (int) (from * rate); i < (int) (to * rate) && i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
            most = juce::jmax (most, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        return most;
    }
}

TEST_CASE ("slices: a cut is just before each hit, and each slice ends where the next starts")
{
    const auto loud = [] (juce::Range<double>) { return 1.0f; };
    const auto quiet = [] (juce::Range<double>) { return 0.0f; };

    auto s = slices::cut ({ 1.0, 3.0 }, { 0.5, 1.0, 1.5, 2.25, 3.5 }, loud);
    REQUIRE (s.size() == 3);
    CHECK (s[0].start == 1.0);
    CHECK (s[1].start == doctest::Approx (1.5 - slices::lead));
    CHECK (s[0].end == s[1].start);
    CHECK (s[1].end == s[2].start);
    CHECK (s[2].end == 3.0);

    // What comes before the first hit is kept unless it's silent.
    CHECK (slices::cut ({ 1.0, 3.0 }, { 1.5, 2.0 }, loud).size() == 3);
    CHECK (slices::cut ({ 1.0, 3.0 }, { 1.5, 2.0 }, quiet).size() == 2);
    CHECK (slices::cut ({ 1.0, 3.0 }, {}, loud).empty());

    // More hits than pads: the quiet ones stay in the slice before them.
    std::vector<double> many;
    for (int i = 0; i < 24; ++i)
        many.push_back (0.1 * i);
    s = slices::cut ({ 0.0, 2.4 }, many, [] (juce::Range<double> r) { return juce::roundToInt (r.getStart() * 10.0) % 3 == 2 ? 0.1f : 0.8f; });
    REQUIRE (s.size() == 16);
    CHECK (s[0].start == 0.0);
    CHECK (s[1].end - s[1].start == doctest::Approx (0.2)); // 0.1, and the quiet one at 0.2
    CHECK (s.back().end == 2.4);
}

TEST_CASE ("slices: two parts of a file read for pads are the file again where they meet")
{
    TempFolder temp;
    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    const auto file = writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.5f);
    double fileRate = 0;
    const auto all = readAudio (file, &fileRate);
    const auto a = drums::readSample (formats, file, fileRate, 0.0, 0.4), b = drums::readSample (formats, file, fileRate, 0.4, 0.0);
    REQUIRE (a != nullptr);
    REQUIRE (b != nullptr);
    const auto join = juce::roundToInt (0.4 * fileRate);
    CHECK (a->length() > join);
    CHECK (b->length() == all.getNumSamples() - join);

    float most = 0;
    for (int i = 0; i < all.getNumSamples(); ++i)
    {
        const auto sum = (i < a->length() ? a->left[(size_t) i] : 0.0f) + (i >= join ? b->left[(size_t) (i - join)] : 0.0f);
        most = juce::jmax (most, std::abs (sum - all.getSample (0, i)));
    }
    CHECK (most < 1.0e-4f);
    CHECK (drums::readSample (formats, file, fileRate, 5.0, 6.0) == nullptr);

    // The part is kept with the pad, and tells its sound from another part's.
    auto pads = drums::padsFrom ({});
    pads[0].file = pads[1].file = "audio/Tone.wav";
    pads[1].start = 0.25;
    pads[1].end = 0.5;
    CHECK (drums::padsFrom (drums::toProperty (pads)) == pads);
    CHECK (drums::soundKey (pads[0]) != drums::soundKey (pads[1]));
    CHECK (drums::padsFrom (R"([{"note":36,"file":"a.wav","start":2,"end":1}])")[0].start == 0.0);
}

TEST_CASE ("slices: a loop on pads sounds as it did, and undo brings the clip back")
{
    LoopSong s (0.5, 2.0);
    const auto before = s.render();
    auto* midi = s.slice();
    CHECK (notesOf (*midi) == "36@0.5 37@1 38@1.5 39@2");
    CHECK (s.clip->isMuted());
    CHECK (te::getAudioTracks (s.edit).size() == 2);

    const auto after = s.render();
    CHECK (before.getMagnitude (0, before.getNumSamples()) > 0.3f);
    CHECK (difference (before, after, 0.52, 2.45) < 0.02f);

    auto* drums = dynamic_cast<DrumSampler*> (instruments::userPlugins (*te::getAudioTracks (s.edit)[1])[0]);
    REQUIRE (drums != nullptr);
    CHECK (drums->pads()[3].name == "Slice 4");
    CHECK (drums->pads()[4].file.isEmpty()); // the kit's own from there
    CHECK (s.song->getAudioFolder().getNumberOfChildFiles (juce::File::findFiles) == 1); // one file for all

    REQUIRE (s.edit.getUndoManager().undo());
    CHECK (te::getAudioTracks (s.edit).size() == 1);
    CHECK_FALSE (s.clip->isMuted());
    CHECK (difference (before, s.render(), 0.0, 2.5) < 1.0e-4f);
    REQUIRE (s.edit.getUndoManager().redo());
    CHECK (difference (after, s.render(), 0.0, 2.5) < 1.0e-4f);
}

TEST_CASE ("slices: trimmed, repeated, stretched and tempo-following clips")
{
    SUBCASE ("trimmed: only what it plays")
    {
        LoopSong s (0.0, 1.0, 0.5);
        CHECK (notesOf (*s.slice()) == "36@0 37@0.5");
    }
    SUBCASE ("silence first: no pad for it")
    {
        LoopSong s (0.0, 2.0, 0.0, 0.25);
        CHECK (notesOf (*s.slice()) == "36@0.25 37@0.75 38@1.25 39@1.75");
    }
    SUBCASE ("repeated: the same pads again")
    {
        LoopSong s (0.0, 1.0);
        cliploop::loopTo (*s.clip, TimePosition::fromSeconds (2.5));
        REQUIRE (cliploop::loops (*s.clip));
        CHECK (notesOf (*s.slice()) == "36@0 36@1 36@2 37@0.5 37@1.5");
    }
    SUBCASE ("at half speed: the hits twice as far apart")
    {
        LoopSong s (0.0, 2.0);
        REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
        CHECK (notesOf (*s.slice()) == "36@0 37@1 38@2 39@3");
    }
    SUBCASE ("following the tempo: on the song's beats")
    {
        LoopSong s (0.0, 2.0);
        REQUIRE (cliptempo::setFollows (*s.clip, true, 60.0).isEmpty()); // the song is at 120
        CHECK (notesOf (*s.slice()) == "36@0 37@0.25 38@0.5 39@0.75");
    }
    SUBCASE ("following the tempo in 6/8: on the song's beats, which are eighths")
    {
        LoopSong s (0.0, 2.0);
        tempo::setMeters (s.clip->edit, { { 0, 6 } }, 8);
        REQUIRE (cliptempo::setFollows (*s.clip, true, 60.0).isEmpty());
        CHECK (notesOf (*s.slice()) == "36@0 37@0.25 38@0.5 39@0.75");
    }
    SUBCASE ("reversed: refused")
    {
        LoopSong s (0.0, 2.0);
        s.clip->setIsReversed (true);
        CHECK (slices::problemWith (*s.clip).isNotEmpty());
    }
}
