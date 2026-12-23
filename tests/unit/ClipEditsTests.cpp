#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/Exporter.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    /** A 48 kHz mono 32-bit float WAV: a 220 Hz sine at 0.5 for `loudSeconds`, then silence. */
    juce::File writeHalfLoud (const juce::File& file, double loudSeconds, double totalSeconds)
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (32)
                                                       .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        REQUIRE (writer != nullptr);

        juce::AudioBuffer<float> buffer (1, (int) (totalSeconds * rate));
        buffer.clear();
        for (int i = 0; i < (int) (loudSeconds * rate); ++i)
            buffer.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate));

        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        return file;
    }

    te::WaveAudioClip* importOne (Project& song, const juce::File& file)
    {
        juce::StringArray errors;
        const auto clips = song.importAudio ({ file }, nullptr, tracktion::TimePosition(), errors);
        REQUIRE (clips.size() == 1);
        return dynamic_cast<te::WaveAudioClip*> (clips[0]);
    }

    juce::AudioBuffer<float> exportSong (te::Edit& edit, const juce::File& dest, double sampleRate)
    {
        Exporter exporter;
        Exporter::Settings s;
        s.bitDepth = 32;
        s.sampleRate = sampleRate;
        s.tailSeconds = 0;
        bool done = false;
        juce::File written;
        exporter.start (edit, s, dest, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
        REQUIRE (waitFor ([&] { return done; }, 30000));
        return readAudio (written);
    }

    /** Peak level (linear) of channel 0 between two times. */
    float peakBetween (const juce::AudioBuffer<float>& audio, double from, double to)
    {
        const auto a = juce::jlimit (0, audio.getNumSamples(), (int) (from * rate));
        const auto b = juce::jlimit (0, audio.getNumSamples(), (int) (to * rate));
        return b > a ? audio.getMagnitude (0, a, b - a) : 0.0f;
    }
}

TEST_CASE ("fade curves by name, and back")
{
    for (const auto* name : { "linear", "convex", "concave", "s" })
        CHECK (clipedits::nameOf (*clipedits::curveNamed (name)) == name);

    CHECK_FALSE (clipedits::curveNamed ("exponential").has_value());
    CHECK_FALSE (clipedits::curveNamed ("").has_value());
}

TEST_CASE ("fades: the user's lengths stay inside the clip; edge fades and crossfades are derived")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto* clip = importOne (*song, writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0));
    REQUIRE (clip != nullptr);

    // Nothing set: no user fades, and with the defaults Tracktion plays 5 ms edge fades.
    CHECK (clipedits::fadesOf (*clip).in == 0);
    clipedits::sync (*clip, {});
    CHECK (clip->getFadeIn().inSeconds() == doctest::Approx (clipedits::edgeFadeSeconds));
    CHECK (clip->getFadeOut().inSeconds() == doctest::Approx (clipedits::edgeFadeSeconds));
    CHECK (clip->getAutoCrossfade());

    // Edge fades off: nothing at the edges.
    clipedits::sync (*clip, { false, false });
    CHECK (clip->getFadeIn().inSeconds() == 0);
    CHECK_FALSE (clip->getAutoCrossfade());

    // The user's fades, longer than the clip together: each is held to the clip's length (3 s
    // becomes 2 s), then both shrink in proportion (2 + 1 -> 4/3 + 2/3).
    clipedits::Fades f;
    f.in = 3.0;
    f.out = 1.0;
    f.outCurve = te::AudioFadeCurve::sCurve;
    clipedits::setFades (*clip, f, nullptr);
    const auto stored = clipedits::fadesOf (*clip);
    CHECK (stored.in + stored.out == doctest::Approx (2.0));
    CHECK (stored.in == doctest::Approx (4.0 / 3.0));
    CHECK (stored.outCurve == te::AudioFadeCurve::sCurve);

    clipedits::sync (*clip, {});
    CHECK (clip->getFadeIn().inSeconds() == doctest::Approx (4.0 / 3.0));
    CHECK (clip->getFadeOutType() == te::AudioFadeCurve::sCurve);

    // Undo puts the user's value back in one step.
    auto& um = song->getEdit().getUndoManager();
    um.beginNewTransaction();
    clipedits::setFades (*clip, { 0.25, 0.25 }, &um);
    CHECK (clipedits::fadesOf (*clip).in == doctest::Approx (0.25));
    um.undo();
    CHECK (clipedits::fadesOf (*clip).in == doctest::Approx (4.0 / 3.0));
}

TEST_CASE ("a split leaves no fade at the cut")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto* clip = importOne (*song, writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0));
    clipedits::setFades (*clip, { 0.3, 0.4 }, nullptr);

    auto* track = dynamic_cast<te::ClipTrack*> (clip->getTrack());
    auto* right = dynamic_cast<te::AudioClipBase*> (track->splitClip (*clip, tracktion::TimePosition::fromSeconds (1.0)));
    REQUIRE (right != nullptr);
    clipedits::afterSplit (*clip, *right, nullptr);

    CHECK (clipedits::fadesOf (*clip).in == doctest::Approx (0.3));
    CHECK (clipedits::fadesOf (*clip).out == 0);
    CHECK (clipedits::fadesOf (*right).in == 0);
    CHECK (clipedits::fadesOf (*right).out == doctest::Approx (0.4));
}

TEST_CASE ("a fade-in plays: silent at the start, half way up half way through (linear)")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto* clip = importOne (*song, writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0, 220.0, 0.5f));
    clipedits::setFades (*clip, { 1.0, 0.0 }, nullptr);
    clipedits::sync (*clip, {});

    const auto audio = exportSong (song->getEdit(), temp.dir.getChildFile ("fade.wav"), rate);
    CHECK (peakBetween (audio, 0.0, 0.02) < 0.02f);
    CHECK (peakBetween (audio, 0.48, 0.52) == doctest::Approx (0.25).epsilon (0.1));
    CHECK (peakBetween (audio, 1.2, 1.8) == doctest::Approx (0.5).epsilon (0.05));
}

TEST_CASE ("normalize: the gain that brings the clip's peak to the target")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto* clip = importOne (*song, writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0, 220.0, 0.5f));

    const auto peak = clipedits::peakDb (*clip);
    REQUIRE (peak.has_value());
    CHECK (*peak == doctest::Approx (-6.02).epsilon (0.01));
    CHECK (clipedits::normalizeGain (*peak, -1.0) == doctest::Approx (5.02).epsilon (0.01));
    CHECK (clipedits::normalizeGain (-200.0, -1.0) == 24.0); // clamped to Tracktion's range

    clip->setGainDB ((float) clipedits::normalizeGain (*peak, -1.0));
    clipedits::sync (*clip, {});
    const auto audio = exportSong (song->getEdit(), temp.dir.getChildFile ("normalized.wav"), rate);
    CHECK (juce::Decibels::gainToDecibels (peakBetween (audio, 0.1, 1.9)) == doctest::Approx (-1.0).epsilon (0.05));

    // Only the part the clip plays counts: a clip over the silent half has nothing to normalize.
    auto* quiet = importOne (*song, writeHalfLoud (temp.dir.getChildFile ("Half.wav"), 1.0, 2.0));
    quiet->setPosition ({ { quiet->getPosition().getStart(), quiet->getPosition().getStart() + tracktion::TimeDuration::fromSeconds (0.5) },
                          tracktion::TimeDuration::fromSeconds (1.2) });
    CHECK_FALSE (clipedits::peakDb (*quiet).has_value());
}

// The export waited only for the reversed copy's file to appear; Tracktion re-reads the file a
// moment later, and an export started in between came out silent (seen once in fades-test).
TEST_CASE ("an export waits for a reversed copy until Tracktion has finished it, not only until its file appears")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto* clip = importOne (*song, writeHalfLoud (temp.dir.getChildFile ("Half.wav"), 1.0, 2.0));
    REQUIRE (clip != nullptr);
    CHECK (clipedits::playbackCopiesReady (song->getEdit())); // nothing reversed

    // With the background threads busy, the job making the reversed copy waits in the queue.
    BusyBackgroundThreads busy;
    REQUIRE (busy.allBusy());
    clip->setIsReversed (true);
    const auto copy = clip->getPlaybackFile();
    REQUIRE (waitFor ([&] { return engine().getRenderManager().isProxyBeingGenerated (copy); }));
    CHECK_FALSE (clipedits::playbackCopiesReady (song->getEdit()));

    // A file where the copy goes, while the job isn't done: as at the end of every reverse.
    copy.getFile().getParentDirectory().createDirectory();
    REQUIRE (copy.getFile().replaceWithText ("not audio yet"));
    CHECK_FALSE (clipedits::playbackCopiesReady (song->getEdit()));

    busy.release();
    REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (song->getEdit()); }, 20000));
    const auto audio = exportSong (song->getEdit(), temp.dir.getChildFile ("reversed.wav"), rate);
    CHECK (peakBetween (audio, 0.05, 0.9) < 0.01f);  // the silent half first
    CHECK (peakBetween (audio, 1.1, 1.6) == doctest::Approx (0.5).epsilon (0.05));
}

TEST_CASE ("reverse plays the clip backwards, and the song reopens the same")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto* clip = importOne (*song, writeHalfLoud (temp.dir.getChildFile ("Half.wav"), 1.0, 2.0));
    REQUIRE (clip != nullptr);

    clip->setIsReversed (true);
    CHECK (clip->getPosition().getOffset().inSeconds() == doctest::Approx (0.0)); // the whole file, backwards
    clipedits::setFades (*clip, { 0.0, 0.25, te::AudioFadeCurve::linear, te::AudioFadeCurve::concave }, nullptr);
    clipedits::sync (*clip, {});

    // Tracktion plays a reversed copy of the file, made in the background.
    auto& edit = song->getEdit();
    const auto audio = [&]
    {
        juce::AudioBuffer<float> result;
        waitFor ([&]
        {
            result = exportSong (edit, temp.dir.getChildFile ("reversed.wav"), rate);
            return peakBetween (result, 1.1, 1.6) > 0.4f;
        }, 20000);
        return result;
    }();

    CHECK (peakBetween (audio, 0.05, 0.9) < 0.01f);  // the silent half first
    CHECK (peakBetween (audio, 1.1, 1.6) == doctest::Approx (0.5).epsilon (0.05));

    // Saved and reopened: still reversed, over the same stretch, with the same fades.
    const auto saved = song->toJson();
    const auto& c = saved["tracks"][0]["clips"][0];
    CHECK ((bool) c["reversed"]);
    CHECK ((double) c["fadeOut"] == doctest::Approx (0.25));
    CHECK (c["fadeOutCurve"].toString() == "concave");
    CHECK_FALSE (c.hasProperty ("fadeIn"));
    CHECK ((int) saved["version"] == format::currentVersion);

    juce::StringArray warnings;
    juce::String error;
    auto reopened = Project::open (engine(), song->getBundle(), error, warnings, &saved);
    REQUIRE (reopened != nullptr);
    CHECK (juce::JSON::toString (reopened->toJson(), true) == juce::JSON::toString (saved, true));
}

TEST_CASE ("an older song (format 8) opens with no fades, forwards")
{
    juce::var project (new juce::DynamicObject());
    project.getDynamicObject()->setProperty ("format", format::formatName);
    project.getDynamicObject()->setProperty ("version", 8);
    REQUIRE (format::migrate (project).wasOk());
    CHECK ((int) project["version"] == format::currentVersion);
}

// Arranging step 8: fades, crossfades and clip gain together, against a reference render, so a
// Tracktion update or a change in clipedits::sync can't change what a comped part sounds like
// without someone listening first.
TEST_CASE ("fades and clip gain golden audio: a convex fade-in, a crossfade, an s-curve fade-out, two gains")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();

    // A: 220 Hz from 0 s to 2 s, fading in over 0.5 s (convex), at -6 dB.
    auto* a = importOne (*song, writeSine (temp.dir.getChildFile ("A.wav"), 2.0, 220.0, 0.5f));
    REQUIRE (a != nullptr);
    auto* track = dynamic_cast<te::AudioTrack*> (a->getTrack());
    REQUIRE (track != nullptr);

    // B: 330 Hz from 1.5 s to 3.5 s on the same track (the half second they overlap is a derived
    // crossfade), fading out over 0.75 s (s-curve), at +3 dB.
    const auto bFile = writeSine (temp.dir.getChildFile ("B.wav"), 2.0, 330.0, 0.5f);
    auto bClip = track->insertWaveClip ("B", bFile, { { tracktion::TimePosition::fromSeconds (1.5), tracktion::TimePosition::fromSeconds (3.5) }, {} }, false);
    auto* b = dynamic_cast<te::WaveAudioClip*> (bClip.get());
    REQUIRE (b != nullptr);

    clipedits::Fades fa;
    fa.in = 0.5;
    fa.inCurve = te::AudioFadeCurve::convex;
    clipedits::setFades (*a, fa, nullptr);
    a->setGainDB (-6.0f);

    clipedits::Fades fb;
    fb.out = 0.75;
    fb.outCurve = te::AudioFadeCurve::sCurve;
    clipedits::setFades (*b, fb, nullptr);
    b->setGainDB (3.0f);

    clipedits::sync (*a, {});
    clipedits::sync (*b, {});

    const auto audio = exportSong (edit, temp.dir.getChildFile ("mix.wav"), rate);
    REQUIRE (audio.getNumSamples() >= (int) (3.4 * rate));

    // The shape, in words: silent at the start, A at -6 dB, B at +3 dB, silent at the end.
    CHECK (peakBetween (audio, 0.0, 0.01) < 0.02f);
    CHECK (juce::Decibels::gainToDecibels (peakBetween (audio, 0.7, 1.4)) == doctest::Approx (-6.0 - 6.02).epsilon (0.03));
    CHECK (juce::Decibels::gainToDecibels (peakBetween (audio, 2.1, 2.7)) == doctest::Approx (3.0 - 6.02).epsilon (0.05));
    CHECK (peakBetween (audio, 3.49, 3.5) < 0.02f);

    // If this fails after an intended change, listen to both files, then update the reference
    // with LABEL_UPDATE_GOLDEN=1 and commit it.
    const auto golden = juce::File (LABEL_GOLDEN_DIR).getChildFile ("fades-gain.wav");
    juce::AudioBuffer<float> mono (1, audio.getNumSamples());
    mono.copyFrom (0, 0, audio, 0, 0, audio.getNumSamples());

    if (juce::SystemStats::getEnvironmentVariable ("LABEL_UPDATE_GOLDEN", {}).isNotEmpty() || ! golden.existsAsFile())
    {
        golden.getParentDirectory().createDirectory();
        golden.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (golden.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (mono, 0, mono.getNumSamples());
        writer.reset();
        FAIL_CHECK ("Wrote a new golden file (" << golden.getFullPathName() << "): listen to it, then commit it.");
        return;
    }

    const auto reference = readAudio (golden);
    REQUIRE (reference.getNumSamples() == mono.getNumSamples());

    double signal = 0, difference = 0;
    for (int i = 0; i < reference.getNumSamples(); ++i)
    {
        const auto r = (double) reference.getSample (0, i);
        const auto d = r - mono.getSample (0, i);
        signal += r * r;
        difference += d * d;
    }

    // 24-bit reference: rounding alone stays far above this.
    CHECK (10.0 * std::log10 (signal / std::max (difference, 1e-30)) > 60.0);
}

TEST_CASE ("an audio track the app named takes its first file's name, as part of the import")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    REQUIRE (song != nullptr);
    auto& edit = song->getEdit();
    const auto file = writeSine (temp.dir.getChildFile ("Rain.wav"), 0.5, 220.0, 0.25f);

    const auto addTrack = [&] (const juce::String& name)
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        track->setName (name);
        return track;
    };
    const auto import = [&] (te::AudioTrack& track, double at)
    {
        juce::StringArray errors;
        CHECK (song->importAudio ({ file }, &track, tracktion::TimePosition::fromSeconds (at), errors).size() == 1);
    };

    auto plain = addTrack ("Audio 12"), named = addTrack ("Audio B"), instrument = addTrack ("Audio 2");
    instruments::setKind (*instrument, "instrument");
    edit.getUndoManager().beginNewTransaction ("Import");
    import (*plain, 0.0);
    CHECK (plain->getName() == "Rain");
    edit.getUndoManager().undo();
    CHECK (plain->getName() == "Audio 12");

    import (*named, 0.0);
    CHECK (named->getName() == "Audio B");
    import (*instrument, 0.0);
    CHECK (instrument->getName() == "Audio 2");

    // Named "Audio 1" by hand after something was on it: left alone.
    named->setName ("Audio 1");
    import (*named, 2.0);
    CHECK (named->getName() == "Audio 1");
}
