// Label's sampler (dsp/SamplePlayer, dsp/Sampler): notes play the recording at their pitch, the
// envelope, loops, one-shots and the pedal, and an instrument with a sound of the user's in a song.
#include "TestHelpers.h"
#include "daw/DrumFiles.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Presets.h"
#include "daw/Project.h"
#include "daw/Templates.h"
#include "dsp/Sampler.h"

#include <thread>

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    std::shared_ptr<const drums::Sample> sampleOf (int length, const std::function<float (int)>& value)
    {
        auto s = std::make_shared<drums::Sample>();
        for (int i = 0; i < length; ++i)
        {
            s->left.push_back (value (i));
            s->right.push_back (-value (i));
        }
        return s;
    }

    std::shared_ptr<const drums::Sample> flat (int length)       { return sampleOf (length, [] (int) { return 1.0f; }); }

    sampler::Shape plain()
    {
        sampler::Shape s;
        s.release = 0.01f;
        return s;
    }

    std::vector<float> block (sampler::Player& player, int count, const std::function<void()>& before = {}, const sampler::Shape& shape = plain())
    {
        std::vector<float> l ((size_t) count), r ((size_t) count);
        player.beginBlock (shape);
        if (before)
            before();
        player.render (l.data(), r.data(), count);
        player.endBlock();
        for (size_t i = 0; i < l.size(); ++i)
            REQUIRE (r[i] == -l[i]);
        return l;
    }

    struct SamplerSong
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::Plugin::Ptr plugin;
        te::MidiClip::Ptr clip;

        SamplerSong()
        {
            auto& edit = song->getEdit();
            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
            instruments::setKind (*track, "instrument");
            plugin = instruments::create (edit, "sampler");
            REQUIRE (dynamic_cast<Sampler*> (plugin.get()) != nullptr);
            instruments::appendUserPlugin (*track, plugin);
            clip = track->insertMIDIClip ("Notes", { {}, tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
        }

        Sampler& sampler()      { return dynamic_cast<Sampler&> (*plugin); }

        void note (int pitch, double beat, double beats)
        {
            clip->getSequence().addNote (pitch, tracktion::BeatPosition::fromBeats (beat), tracktion::BeatDuration::fromBeats (beats), 127, 0, nullptr);
        }

        void load (const juce::File& file, const std::function<void (sampler::Settings&)>& change = {})
        {
            auto s = sampler::settingsFor (engine().getAudioFileFormatManager().readFormatManager, file);
            s.file = drumfiles::bringIn (file, song->getBundle());
            if (change)
                change (s);
            sampler().setSound (s, nullptr);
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

    /** Times it goes up through zero each second. */
    double pitchOf (const juce::AudioBuffer<float>& a, double from, double to, double sampleRate = rate)
    {
        int crossings = 0;
        for (int i = (int) (from * sampleRate) + 1; i < juce::jmin (a.getNumSamples(), (int) (to * sampleRate)); ++i)
            crossings += a.getSample (0, i - 1) < 0 && a.getSample (0, i) >= 0 ? 1 : 0;
        return crossings / (to - from);
    }
}

TEST_CASE ("sample player: the root note plays the recording exactly; an octave up in half the time")
{
    const auto ramp = sampleOf (1000, [] (int i) { return (float) i / 1000.0f; });
    sampler::Player player;
    player.setSound (sampler::prepared (ramp, 60, 0, 0, 0, 0, false, rate));
    player.prepare (rate);

    const auto same = block (player, 1200, [&] { player.noteOn (60, 1.0f); });
    for (size_t i = 0; i < 1000; ++i)
        REQUIRE (same[i] == doctest::Approx ((float) i / 1000.0f));
    CHECK (same[1100] == 0.0f);
    CHECK (player.soundingVoices() == 0);

    const auto up = block (player, 600, [&] { player.noteOn (72, 0.5f); });
    CHECK (up[200] == doctest::Approx (0.25f * 0.4f)); // half velocity: a quarter
    CHECK (up[550] == 0.0f);

    // Between recorded frames, and the pitch wheel all the way up is two semitones.
    auto shape = plain();
    shape.semitones = -2.0f;
    CHECK (block (player, 300, [&] { player.bend (1.0f); player.noteOn (60, 1.0f); }, shape)[200] == doctest::Approx (0.2f).epsilon (0.001));
}

TEST_CASE ("sample player: attack, decay to the sustain level, release, and the sustain pedal")
{
    sampler::Player player;
    player.setSound (sampler::prepared (flat (200000), 60, 0, 0, 0, 0, false, rate));
    player.prepare (rate);

    sampler::Shape shape;
    shape.attack = 0.01f;       // 480 frames
    shape.decay = 0.1f;
    shape.sustain = 0.5f;
    shape.release = 0.1f;
    auto out = block (player, 9600, [&] { player.noteOn (64, 1.0f); }, shape);
    CHECK (out[239] == doctest::Approx (0.5f).epsilon (0.01));
    CHECK (out[480] == doctest::Approx (1.0f).epsilon (0.01));
    CHECK (out[9599] == doctest::Approx (0.5f).epsilon (0.01));

    out = block (player, 4800, [&] { player.noteOff (64); }, shape);
    CHECK (out[4799] == doctest::Approx (0.0005f).epsilon (0.05)); // 60 dB down after its 0.1 s
    block (player, 4800, {}, shape);
    CHECK (player.soundingVoices() == 0);

    block (player, 480, [&] { player.pedal (true); player.noteOn (64, 1.0f); player.noteOff (64); }, shape);
    CHECK (block (player, 9600, {}, shape)[9599] == doctest::Approx (0.5f).epsilon (0.01)); // the pedal holds it
    block (player, 9600, [&] { player.pedal (false); }, shape);
    CHECK (player.soundingVoices() == 0);

    // Down to nothing: the note is over though its key is held.
    shape.sustain = 0;
    block (player, 9600, [&] { player.noteOn (64, 1.0f); }, shape);
    CHECK (player.soundingVoices() == 0);
}

TEST_CASE ("sample player: a loop goes round smoothly while the note is held; a one-shot ignores its end")
{
    // A 100 Hz tone looped over a length that isn't whole waves: the crossfade hides the joint.
    const auto tone = sampleOf (24000, [] (int i) { return 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * i / rate); });
    sampler::Player player;
    player.setSound (sampler::prepared (tone, 60, 0, 0, 4800, 9731, false, rate));
    player.prepare (rate);
    const auto out = block (player, 96000, [&] { player.noteOn (60, 1.0f); });
    CHECK (player.soundingVoices() == 1);
    float jump = 0;
    for (size_t i = 1; i < out.size(); ++i)
        jump = juce::jmax (jump, std::abs (out[i] - out[i - 1]));
    CHECK (jump < 0.012f); // the tone's own steepest step is 0.0065
    block (player, 4800, [&] { player.noteOff (60); });
    CHECK (player.soundingVoices() == 0);

    // From the recording's first frame there's nothing before it to blend with, and still no click;
    // it keeps its length, and a loop of one wave stays as it is.
    auto whole = sampler::prepared (tone, 60, 0, 0, 0, 9731, false, rate);
    CHECK (whole->loopEnd - whole->loopStart == 9731);
    CHECK (whole->crossfade > 0);
    CHECK (sampler::prepared (tone, 60, 0, 0, 0, 480, false, rate)->crossfade == 0);
    player.setSound (std::move (whole));
    const auto round = block (player, 48000, [&] { player.noteOn (60, 1.0f); });
    jump = 0;
    for (size_t i = 1; i < round.size(); ++i)
        jump = juce::jmax (jump, std::abs (round[i] - round[i - 1]));
    CHECK (jump < 0.012f);
    block (player, 4800, [&] { player.noteOff (60); });

    player.setSound (sampler::prepared (flat (4800), 60, 0, 0, 0, 0, true, rate));
    CHECK (block (player, 4700, [&] { player.noteOn (60, 1.0f); player.noteOff (60); })[4699] == 1.0f);
    block (player, 200);
    CHECK (player.soundingVoices() == 0);
}

TEST_CASE ("sample player: when playback stops or moves, one-shots end too and the pitch wheel is centred")
{
    sampler::Player player;
    player.setSound (sampler::prepared (flat (96000), 60, 0, 0, 0, 0, true, rate));
    player.prepare (rate);
    block (player, 4800, [&] { player.noteOn (60, 1.0f); player.bend (1.0f); });
    CHECK (player.soundingVoices() == 1);
    block (player, 480, [&] { player.jumped(); });
    CHECK (player.soundingVoices() == 0);

    const auto ramp = sampleOf (1000, [] (int i) { return (float) i / 1000.0f; });
    player.setSound (sampler::prepared (ramp, 60, 0, 0, 0, 0, true, rate));
    CHECK (block (player, 200, [&] { player.noteOn (60, 1.0f); })[100] == doctest::Approx (0.1f)); // as recorded
}

TEST_CASE ("sample player: a part of a recording starts and ends without a click")
{
    sampler::Player player;
    player.setSound (sampler::prepared (flat (20000), 60, 5000, 9800, 0, 0, false, rate));
    player.prepare (rate);
    const auto out = block (player, 6000, [&] { player.noteOn (60, 1.0f); });
    CHECK (out[0] < 0.02f);
    CHECK (out[2400] == 1.0f);
    CHECK (std::abs (out[4799]) < 0.02f);
    CHECK (out[4801] == 0.0f);
}

TEST_CASE ("sample player: more notes than it has voices, and sounds changed from another thread")
{
    sampler::Player player;
    player.setSound (sampler::prepared (flat (48000), 60, 0, 0, 0, 0, false, rate));
    player.prepare (rate);
    block (player, 64, [&] { for (int n = 20; n < 100; ++n) player.noteOn (n, 0.1f); });
    CHECK (player.soundingVoices() <= sampler::Player::maxVoices + sampler::Player::maxFading);
    block (player, 480);
    CHECK (player.soundingVoices() == sampler::Player::maxVoices);
    player.stopAll();
    block (player, 480);
    block (player, 16);
    CHECK (player.soundingVoices() == 0);

    std::atomic<bool> stop { false };
    std::thread audio ([&]
    {
        std::vector<float> l (256), r (256);
        for (int n = 0; ! stop; ++n)
        {
            player.beginBlock (plain());
            player.noteOn (40 + n % 40, 0.5f);
            player.noteOff (40 + (n + 20) % 40);
            player.render (l.data(), r.data(), 256);
            player.endBlock();
        }
    });
    for (int i = 0; i < 300; ++i)
    {
        player.setSound (sampler::prepared (flat (500 + i), 60, 0, 0, 0, 0, false, rate));
        std::this_thread::sleep_for (std::chrono::microseconds (100));
    }

    // Old ones are let go of, once the audio thread has moved on to later ones. On a busy computer
    // it may not even have started by now, so this waits for it.
    const auto letGo = waitFor ([&]
    {
        player.setSound (sampler::prepared (flat (500), 60, 0, 0, 0, 0, false, rate));
        return player.soundsHeld() < 100;
    }, 20000);
    stop = true;
    audio.join();
    CHECK (letGo);
}

TEST_CASE ("sampler settings: only what differs is written, and damaged ones are put in order")
{
    CHECK (sampler::toProperty ({}).isEmpty());
    CHECK (sampler::settingsFrom ("[1, 2").root == 60);
    CHECK (sampler::settingsFrom (R"({ "root": 400, "start": -3, "end": "x", "loopEnd": 1e99 })").root == 127);

    sampler::Settings s;
    s.name = "Vox";
    s.file = "audio/Vox.wav";
    s.length = 2.0;
    s.root = 57;
    s.start = 0.25;
    s.loop = true;
    s.loopStart = 0.5;
    s.loopEnd = 1.5;
    CHECK (sampler::settingsFrom (sampler::toProperty (s)) == s);
    CHECK (sampler::inOrder (s) == s);

    s.start = 1.0;
    s.end = 0.5;
    s.loopEnd = 5.0;
    const auto t = sampler::inOrder (s);
    CHECK (t.end > t.start);
    CHECK (t.loopStart >= t.start);
    CHECK (t.loopStart < t.end);
    CHECK (t.loopEnd == 0.0); // as far as the sound goes

    // A loop that is off keeps its place while the part is trimmed past it.
    s.start = 0;
    s.end = 0.5;
    s.loopStart = 1.0;
    s.loopEnd = 1.5;
    s.loop = false;
    CHECK (sampler::inOrder (s) == s);
    s.loop = s.oneShot = true;
    CHECK (sampler::inOrder (s) == s);
    s.oneShot = false; // in use, and nowhere in the part: the whole part
    CHECK (sampler::inOrder (s).loopStart == 0.0);
    CHECK (sampler::inOrder (s).loopEnd == 0.0);
}

TEST_CASE ("a WAV that names its root note and loop is loaded with them")
{
    TempFolder temp;
    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    const auto file = temp.dir.getChildFile ("Sample.wav");
    {
        std::unordered_map<juce::String, juce::String> meta;
        meta["MidiUnityNote"] = "57";
        meta["NumSampleLoops"] = "1";
        meta["Loop0Identifier"] = "0";
        meta["Loop0Type"] = "0";
        meta["Loop0Start"] = "12000";
        meta["Loop0End"] = "35999";
        meta["Loop0Fraction"] = "0";
        meta["Loop0PlayCount"] = "0";
        juce::AudioBuffer<float> silence (1, 48000);
        silence.clear();
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (16).withMetadataValues (meta));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (silence, 0, 48000));
    }
    const auto s = sampler::settingsFor (formats, file);
    CHECK (s.name == "Sample");
    CHECK (s.root == 57);
    CHECK (s.length == doctest::Approx (1.0));
    CHECK (s.loop);
    CHECK (s.loopStart == doctest::Approx (0.25));
    CHECK (s.loopEnd == doctest::Approx (0.75));

    // An AIFF names markers, not positions: its root note, and no made-up loop.
    const auto aiff = temp.dir.getChildFile ("Sample.aiff");
    {
        std::unordered_map<juce::String, juce::String> meta;
        meta["MidiUnityNote"] = "57";
        meta["Loop0Type"] = "1";
        meta["Loop0StartIdentifier"] = "1";
        meta["Loop0EndIdentifier"] = "2";
        juce::AudioBuffer<float> silence (1, 4800);
        silence.clear();
        std::unique_ptr<juce::OutputStream> stream = aiff.createOutputStream();
        auto writer = juce::AiffAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (16).withMetadataValues (meta));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (silence, 0, 4800));
    }
    CHECK (sampler::settingsFor (formats, aiff).root == 57);
    CHECK_FALSE (sampler::settingsFor (formats, aiff).loop);

    const auto plain = sampler::settingsFor (formats, writeSine (temp.dir.getChildFile ("A3.wav"), 0.5));
    CHECK (plain.root == 60); // a name isn't a promise
    CHECK_FALSE (plain.loop);
}

TEST_CASE ("the sampler in a song: silent without a sound, then notes at their pitch, saved and undone")
{
    SamplerSong s;
    s.note (60, 0.0, 1.0);
    s.note (72, 2.0, 1.0);
    CHECK (peak (s.render(), 0.0, 2.0) == 0.0f);

    s.load (writeSine (s.temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0));
    auto out = s.render();
    CHECK (pitchOf (out, 0.05, 0.45) == doctest::Approx (220.0).epsilon (0.02));
    CHECK (pitchOf (out, 1.05, 1.45) == doctest::Approx (440.0).epsilon (0.02));
    CHECK (peak (out, 0.1, 0.4) == doctest::Approx (0.5f).epsilon (0.05));
    CHECK (peak (out, 0.75, 0.95) < 0.001f); // the note is over, and its release
    CHECK (pitchOf (s.render (44100.0), 0.05, 0.45, 44100.0) == doctest::Approx (220.0).epsilon (0.02));

    // A sample recorded an octave lower than it is asked for, and tuned.
    auto settings = s.sampler().sound();
    settings.root = 72;
    auto& um = s.song->getEdit().getUndoManager();
    um.beginNewTransaction();
    s.sampler().setSound (settings, &um);
    CHECK (pitchOf (s.render(), 1.05, 1.45) == doctest::Approx (220.0).epsilon (0.02));
    um.undo();
    s.sampler().tune->setParameter (12.0f, juce::sendNotificationSync);
    CHECK (s.sampler().sound().root == 60);
    CHECK (pitchOf (s.render(), 0.05, 0.2) == doctest::Approx (440.0).epsilon (0.03));

    const auto bundle = s.temp.dir.getChildFile ("Kept.label");
    REQUIRE (s.song->saveAs (bundle).wasOk());
    juce::String error;
    juce::StringArray warnings;
    {
        auto reopened = Project::open (engine(), bundle, error, warnings);
        REQUIRE (reopened != nullptr);
        CHECK (warnings.isEmpty());
        auto* sampler = dynamic_cast<Sampler*> (instruments::userPlugins (*te::getAudioTracks (reopened->getEdit())[0])[0]);
        REQUIRE (sampler != nullptr);
        CHECK (sampler->sound() == s.sampler().sound());
        CHECK (sampler->tune->getCurrentValue() == 12.0f);
        CHECK_FALSE (sampler->fileMissing());
    }

    bundle.getChildFile ("audio/Tone.wav").deleteFile();
    auto reopened = Project::open (engine(), bundle, error, warnings);
    REQUIRE (reopened != nullptr);
    CHECK (warnings.joinIntoString ("\n").contains ("The sound of the sampler"));
}

TEST_CASE ("the sampler: a one-shot rings to its end in an export")
{
    SamplerSong s;
    s.note (48, 3.0, 0.1); // at 1.5 s, an octave down: 1 s of sound lasts 2
    s.load (writeSine (s.temp.dir.getChildFile ("Tone.wav"), 1.0), [] (auto& settings) { settings.oneShot = true; });
    CHECK (s.sampler().ringSeconds (48) == doctest::Approx (2.0));
    const auto out = s.render (rate, 3.0);
    CHECK (out.getNumSamples() >= (int) (3.45 * rate));
    CHECK (peak (out, 3.2, 3.4) > 0.3f);
}

TEST_CASE ("the sampler: a long release is in the export to its end")
{
    SamplerSong s;
    s.note (60, 3.0, 1.0); // to the song's end, at 2 s
    s.load (writeSine (s.temp.dir.getChildFile ("Tone.wav"), 1.0), [] (auto& settings) { settings.loop = true; });
    s.sampler().release->setParameter (6.0f, juce::sendNotificationSync);
    CHECK (s.sampler().ringSeconds (60, 0.5) == doctest::Approx (6.5));
    CHECK (s.render (rate, 1.0).getNumSamples() >= (int) (7.9 * rate));
}

TEST_CASE ("a sampler's sound goes with a preset and a track template, and into the next song")
{
    const juce::String name ("Label test sampler " + juce::Uuid().toString());
    {
        SamplerSong s;
        s.load (writeSine (s.temp.dir.getChildFile ("Tone.wav"), 0.5), [] (auto& settings) { settings.root = 50; });
        REQUIRE (presets::save (s.sampler(), name, false).wasOk());
        REQUIRE (templates::saveTrack (*te::getAudioTracks (s.song->getEdit())[0], name, false).wasOk());
        CHECK (s.sampler().sound().file == "audio/Tone.wav"); // the song itself is as it was
        s.song->getBundle().deleteRecursively();
    }

    SamplerSong s;
    const auto settings = presets::load (s.sampler(), name);
    REQUIRE (settings.isValid());
    presets::apply (s.sampler(), settings);
    CHECK (s.sampler().sound().file == "audio/Tone.wav");
    CHECK (s.sampler().sound().root == 50);
    CHECK_FALSE (s.sampler().fileMissing());

    juce::String error;
    REQUIRE (templates::addTrack (s.song->getEdit(), name, error) != nullptr);
    auto* added = dynamic_cast<Sampler*> (instruments::userPlugins (*te::getAudioTracks (s.song->getEdit()).getLast())[0]);
    REQUIRE (added != nullptr);
    CHECK_FALSE (added->fileMissing());

    CHECK (presets::remove (s.sampler(), name).wasOk());
    CHECK (templates::deleteTrack (name));
}
