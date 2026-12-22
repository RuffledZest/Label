// Label's drum sampler (dsp/DrumPlayer, DrumSounds, DrumSampler): hits start on their frame, choke
// groups, one-shot and held pads, kits swapped while playing, and the standard kit in a song.
#include "TestHelpers.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "dsp/DrumSampler.h"
#include "dsp/DrumSounds.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A sample holding `value` for `length` frames. */
    std::shared_ptr<const drums::Sample> flat (int length, float value = 1.0f)
    {
        auto s = std::make_shared<drums::Sample>();
        s->left.assign ((size_t) length, value);
        s->right.assign ((size_t) length, value);
        return s;
    }

    drums::Pad pad (int note, std::shared_ptr<const drums::Sample> sample)
    {
        drums::Pad p;
        p.note = note;
        p.sample = std::move (sample);
        return p;
    }

    std::unique_ptr<drums::Kit> kitOf (std::vector<drums::Pad> pads)
    {
        auto kit = std::make_unique<drums::Kit>();
        kit->pads = std::move (pads);
        return kit;
    }

    /** One block with `before` called before its sound; the left channel. */
    std::vector<float> block (drums::Player& player, int count, const std::function<void()>& before = {}, std::vector<float>* right = nullptr)
    {
        std::vector<float> l ((size_t) count), r ((size_t) count);
        player.beginBlock();
        if (before)
            before();
        player.render (l.data(), r.data(), count);
        player.endBlock();
        if (right != nullptr)
            *right = r;
        return l;
    }

    /** A song with one Drums track playing (note, beat, length) at 120 bpm. */
    struct DrumSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Plugin::Ptr drums;

        explicit DrumSong (std::vector<std::tuple<int, double, double>> hits, double beats = 8.0)
        {
            auto& edit = song->getEdit();
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            instruments::setKind (*track, "instrument");
            drums = instruments::create (edit, "drums");
            REQUIRE (dynamic_cast<DrumSampler*> (drums.get()) != nullptr);
            instruments::appendUserPlugin (*track, drums);
            auto clip = track->insertMIDIClip ("Beat", { {}, tracktion::TimePosition::fromSeconds (beats * 0.5) }, nullptr);
            for (const auto& [note, at, length] : hits)
                clip->getSequence().addNote (note, tracktion::BeatPosition::fromBeats (at), tracktion::BeatDuration::fromBeats (length), 127, 0, nullptr);
        }

        juce::AudioBuffer<float> render (double sampleRate = rate, double tail = 0.0)
        {
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.sampleRate = sampleRate;
            settings.tailSeconds = tail;
            bool done = false;
            juce::File written;
            exporter.start (song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
            REQUIRE (waitFor ([&] { return done; }, 30000));
            return readAudio (written);
        }
    };

    float peak (const juce::AudioBuffer<float>& a, double from, double to, double sampleRate = rate)
    {
        const auto s = juce::jmin (a.getNumSamples(), (int) (from * sampleRate)), e = juce::jmin (a.getNumSamples(), (int) (to * sampleRate));
        return a.getMagnitude (s, e - s);
    }
}

TEST_CASE ("drum player: a hit plays its recording exactly, scaled by velocity, gain and pan")
{
    auto sample = std::make_shared<drums::Sample>();
    for (int i = 0; i < 100; ++i)
    {
        sample->left.push_back ((float) i / 100.0f);
        sample->right.push_back ((float) -i / 100.0f);
    }

    auto p = pad (36, sample);
    p.gain = 0.5f;
    p.pan = -0.5f;
    drums::Player player;
    player.setKit (kitOf ({ p }));
    player.prepare (rate);

    std::vector<float> right;
    const auto left = block (player, 128, [&] { player.noteOn (36, 1.0f, 0.0f); player.noteOn (37, 1.0f, 0.0f); }, &right);
    for (size_t i = 0; i < 100; ++i)
    {
        REQUIRE (left[i] == doctest::Approx (0.5f * sample->left[i]));
        REQUIRE (right[i] == doctest::Approx (0.25f * sample->right[i])); // panned left: the right side at half
    }
    CHECK (left[110] == 0.0f); // over
    CHECK (player.soundingVoices() == 0);

    CHECK (block (player, 128, [&] { player.noteOn (36, 0.5f, 0.0f); })[80] == doctest::Approx (0.5f * 0.25f * 0.8f));
}

TEST_CASE ("drum player: an octave up plays in half the time, and tuned hits follow the recording")
{
    auto sample = std::make_shared<drums::Sample>();
    for (int i = 0; i < 4800; ++i)
        sample->left.push_back ((float) std::sin (juce::MathConstants<double>::twoPi * 200.0 * i / rate));
    sample->right = sample->left;

    drums::Player player;
    player.setKit (kitOf ({ pad (36, sample) }));
    player.prepare (rate);

    const auto up = block (player, 4800, [&] { player.noteOn (36, 1.0f, 12.0f); });
    for (size_t i = 10; i < 2300; ++i)
        REQUIRE (up[i] == doctest::Approx (sample->left[i * 2]).epsilon (0.001));
    CHECK (up[2500] == 0.0f);

    // 7 semitones up is 200 Hz * 1.4983.
    const auto fifth = block (player, 4800, [&] { player.noteOn (36, 1.0f, 7.0f); });
    double worst = 0;
    for (int i = 10; i < 3000; ++i)
        worst = juce::jmax (worst, std::abs (fifth[(size_t) i] - std::sin (juce::MathConstants<double>::twoPi * 200.0 * std::exp2 (7.0 / 12.0) * i / rate)));
    CHECK (worst < 0.001);
}

TEST_CASE ("drum player: choke groups, one-shot and held pads, and decay")
{
    const auto one = (int) rate; // a second long
    auto open = pad (46, flat (one)), closed = pad (42, flat (one, 0.25f)), kick = pad (36, flat (one)), held = pad (60, flat (one)), fading = pad (61, flat (one));
    open.choke = closed.choke = 1;
    held.oneShot = false;
    fading.decaySeconds = 0.5f;

    drums::Player player;
    player.setKit (kitOf ({ open, closed, kick, held, fading }));
    player.prepare (rate);

    SUBCASE ("the closed hat ends the open one without a jump, not the kick")
    {
        block (player, 480, [&] { player.noteOn (46, 1.0f, 0.0f); });
        const auto after = block (player, 480, [&] { player.noteOn (42, 1.0f, 0.0f); });
        CHECK (after[0] == doctest::Approx (1.25f));
        for (size_t i = 1; i < after.size(); ++i)
            REQUIRE (std::abs (after[i] - after[i - 1]) < 0.01f);
        CHECK (after[400] == doctest::Approx (0.25f)); // only the closed one is left

        block (player, 480, [&] { player.noteOn (36, 1.0f, 0.0f); player.noteOn (42, 1.0f, 0.0f); });
        CHECK (block (player, 480)[0] == doctest::Approx (1.25f)); // the kick rings on
    }

    SUBCASE ("a one-shot ignores the note's end; a held pad fades at it")
    {
        block (player, 480, [&] { player.noteOn (36, 1.0f, 0.0f); });
        CHECK (block (player, 480, [&] { player.noteOff (36); })[479] == doctest::Approx (1.0f));
        block (player, one);
        block (player, 480, [&] { player.noteOn (60, 1.0f, 0.0f); });
        const auto end = block (player, 4800, [&] { player.noteOff (60); });
        CHECK (end[0] == doctest::Approx (1.0f));
        CHECK (end[4000] == 0.0f);
    }

    SUBCASE ("decay: 60 dB down after its time")
    {
        const auto out = block (player, one, [&] { player.noteOn (61, 1.0f, 0.0f); });
        CHECK (juce::Decibels::gainToDecibels (out[(size_t) one / 4]) == doctest::Approx (-30.0f).epsilon (0.01));
        CHECK (juce::Decibels::gainToDecibels (out[(size_t) one / 2]) == doctest::Approx (-60.0f).epsilon (0.01));
    }

    SUBCASE ("turned off and on again: nothing is left of the hits before")
    {
        block (player, 480, [&] { player.noteOn (36, 1.0f, 0.0f); });
        player.clear();
        CHECK (block (player, 480)[0] == 0.0f);
    }

    SUBCASE ("a stop fades everything")
    {
        block (player, 480, [&] { player.noteOn (36, 1.0f, 0.0f); player.noteOn (46, 1.0f, 0.0f); });
        player.stopAll();
        CHECK (block (player, 480)[479] == 0.0f);
        CHECK (player.soundingVoices() == 0);
    }

    SUBCASE ("more hits than voices: the newest always sounds, the oldest fades without a click")
    {
        block (player, 16, [&] { for (int i = 0; i < drums::Player::maxVoices + 5; ++i) player.noteOn (36, 1.0f, 0.0f); });
        CHECK (player.soundingVoices() == drums::Player::maxVoices + 5); // five on their way out
        auto last = block (player, 480)[479];
        CHECK (player.soundingVoices() == drums::Player::maxVoices);
        CHECK (last == doctest::Approx ((float) drums::Player::maxVoices));

        const auto hit = block (player, 480, [&] { player.noteOn (46, 1.0f, 0.0f); });
        CHECK (hit[0] == doctest::Approx (last + 1.0f)); // it sounds at once
        for (size_t i = 1; i < hit.size(); ++i)
            REQUIRE (std::abs (hit[i] - hit[i - 1]) < 0.01f);
        CHECK (hit[479] == doctest::Approx (last)); // in the place of the oldest

        // Far more than there is room for: still no trouble.
        block (player, 16, [&] { for (int i = 0; i < 500; ++i) player.noteOn (36, 1.0f, 0.0f); });
        CHECK (player.soundingVoices() <= drums::Player::maxVoices + drums::Player::maxFading);
    }
}

TEST_CASE ("drum player: a kit swapped mid-hit stays in memory until its last hit is over")
{
    std::weak_ptr<const drums::Sample> old;
    drums::Player player;
    {
        auto sample = flat (1000);
        old = sample;
        player.setKit (kitOf ({ pad (36, std::move (sample)) }));
    }
    player.prepare (rate);
    block (player, 100, [&] { player.noteOn (36, 1.0f, 0.0f); });

    player.setKit (kitOf ({ pad (36, flat (1000, 0.5f)) }));
    CHECK (block (player, 100)[50] == doctest::Approx (1.0f)); // the old hit goes on
    player.setKit (kitOf ({ pad (36, flat (1000, 0.25f)) }));
    CHECK_FALSE (old.expired());
    CHECK (block (player, 100, [&] { player.noteOn (36, 1.0f, 0.0f); })[50] == doctest::Approx (1.25f)); // a new one uses the new kit

    block (player, 1000); // the old hit is over
    player.setKit (kitOf ({ pad (36, flat (1000)) }));
    CHECK (old.expired());
    CHECK (player.kitsHeld() == 2); // the one the audio thread last read, and the new one
}

TEST_CASE ("drum player: kits changed from another thread while it plays")
{
    drums::Player player;
    player.setKit (kitOf ({ pad (36, flat (500)) }));
    player.prepare (rate);
    std::atomic<bool> stop { false }, wrong { false };
    std::atomic<int> blocks { 0 };

    std::thread audio ([&]
    {
        while (! stop)
        {
            const auto out = block (player, 64, [&] { player.noteOn (36, 1.0f, 0.0f); });
            for (auto x : out) // every hit is a kit's own value, 1: a sum of whole numbers
                if (std::abs (x - std::round (x)) > 1.0e-4f)
                    wrong = true;
            ++blocks;
        }
    });

    for (int i = 0; i < 2000; ++i)
        player.setKit (kitOf ({ pad (36, flat (500)) }));
    while (blocks < 50)
        juce::Thread::sleep (1);
    stop = true;
    audio.join();
    CHECK_FALSE (wrong.load());
}

TEST_CASE ("drum sounds: every sound is there, at a sensible level, starts at once and ends in silence")
{
    CHECK (drums::sounds().size() == 16);
    CHECK (drums::makeSound ("nothing") == nullptr);

    for (const auto& s : drums::sounds())
    {
        CAPTURE (s.id);
        const auto sound = drums::makeSound (s.id);
        REQUIRE (sound != nullptr);
        CHECK (sound == drums::makeSound (s.id)); // made once
        REQUIRE (sound->left.size() == sound->right.size());

        float loudest = 0, early = 0;
        for (int i = 0; i < sound->length(); ++i)
        {
            const auto x = juce::jmax (std::abs (sound->left[(size_t) i]), std::abs (sound->right[(size_t) i]));
            REQUIRE (std::isfinite (x));
            loudest = juce::jmax (loudest, x);
            if (i < (int) (0.01 * rate))
                early = juce::jmax (early, x);
        }
        CHECK (loudest > 0.25f);
        CHECK (loudest <= 0.91f);
        CHECK (early > loudest * 0.3f);
        CHECK (sound->left.back() == 0.0f);
    }
}

TEST_CASE ("the Drums instrument: a beat in a song, golden audio")
{
    // Every pad once, an eighth apart, then an open hat a closed one ends.
    std::vector<std::tuple<int, double, double>> hits;
    for (int i = 0; i < 16; ++i)
        hits.emplace_back (36 + i, i * 0.5, 0.05);
    hits.emplace_back (46, 8.0, 0.05);
    hits.emplace_back (42, 8.5, 0.05);
    DrumSong s (hits, 10.0);

    const auto out = s.render();
    for (int i = 0; i < 16; ++i)
        CHECK (peak (out, i * 0.25, i * 0.25 + 0.05) > 0.1f);
    CHECK (peak (out, 4.95, 5.0) < 0.05f);

    const auto again = s.render();
    REQUIRE (again.getNumSamples() == out.getNumSamples());
    for (int i = 0; i < out.getNumSamples(); ++i)
        REQUIRE (again.getSample (0, i) == out.getSample (0, i));

    const auto golden = juce::File (LABEL_GOLDEN_DIR).getChildFile ("drums.wav");
    if (juce::SystemStats::getEnvironmentVariable ("LABEL_UPDATE_GOLDEN", {}).isNotEmpty() || ! golden.existsAsFile())
    {
        golden.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (golden.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
        writer.reset();
        FAIL_CHECK ("Wrote a new golden file (" << golden.getFullPathName() << "): listen to it, then commit it.");
        return;
    }

    const auto reference = readAudio (golden);
    REQUIRE (reference.getNumSamples() == out.getNumSamples());
    double signal = 0, difference = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            const auto a = (double) reference.getSample (ch, i), d = a - out.getSample (ch, i);
            signal += a * a;
            difference += d * d;
        }
    CHECK (10.0 * std::log10 (signal / juce::jmax (difference, 1.0e-30)) > 50.0);
}

TEST_CASE ("the Drums instrument at other sample rates: hits on the same moment, at the same level")
{
    DrumSong s ({ { 37, 1.0, 0.05 } }, 4.0); // the rim, the sharpest start
    const auto reference = s.render (rate);

    for (const auto other : { 44100.0, 96000.0 })
    {
        CAPTURE (other);
        const auto out = s.render (other);
        CHECK (peak (out, 0.4, 0.6, other) == doctest::Approx (peak (reference, 0.4, 0.6)).epsilon (0.1));
        CHECK (peak (out, 0.0, 0.4995, other) < 0.01f);
        CHECK (peak (out, 0.5, 0.501, other) > 0.1f);
    }
}

TEST_CASE ("the Drums instrument's Level and Tune, and its settings after saving")
{
    DrumSong s ({ { 36, 0.0, 0.05 } }, 2.0);
    const auto plain = s.render();
    auto& drums = dynamic_cast<DrumSampler&> (*s.drums);
    drums.level->setParameter (-12.0f, juce::sendNotificationSync);
    CHECK (juce::Decibels::gainToDecibels (peak (s.render(), 0.0, 1.0) / peak (plain, 0.0, 1.0)) == doctest::Approx (-12.0f).epsilon (0.01));
    drums.tune->setParameter (5.0f, juce::sendNotificationSync);

    const auto json = s.song->toJson();
    CHECK (json["tracks"][0]["plugins"][0]["type"].toString() == "labelDrums");
    juce::String error;
    juce::StringArray warnings;
    auto reopened = Project::open (engine(), s.song->getBundle(), error, warnings, &json);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.isEmpty());
    CHECK (juce::JSON::toString (reopened->toJson()) == juce::JSON::toString (json));
    auto* again = dynamic_cast<DrumSampler*> (instruments::userPlugins (*te::getAudioTracks (reopened->getEdit())[0])[0]);
    REQUIRE (again != nullptr);
    CHECK (again->level->getCurrentValue() == doctest::Approx (-12.0f));
    CHECK (again->tune->getCurrentValue() == doctest::Approx (5.0f));

    juce::String name;
    CHECK (again->hasNameForMidiNoteNumber (42, 1, name));
    CHECK (name == "Closed Hat");
    CHECK_FALSE (again->hasNameForMidiNoteNumber (60, 1, name));
}

TEST_CASE ("the Drums instrument: a last hit tuned down rings to its end in an export")
{
    DrumSong s ({ { 49, 3.9, 0.05 } }, 4.0); // a crash just before the end, 2 s
    dynamic_cast<DrumSampler&> (*s.drums).tune->setParameter (-12.0f, juce::sendNotificationSync);
    s.render();
    CHECK (s.drums->getTailLength() == doctest::Approx (4.4).epsilon (0.01));

    const auto out = s.render (rate, 3.0);
    CHECK (out.getNumSamples() == doctest::Approx (6.4 * rate).epsilon (0.01));
    CHECK (peak (out, 5.0, 5.3) > 0.0001f);
}
