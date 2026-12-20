// Warp markers (time and pitch, step 5: docs/plan-time.md): a moment of a clip's file pinned to a
// point on the clip, the audio between markers stretched to meet them. Tracktion's warp time with
// patch 0007 (patches/README.md): played in real time, each stretch of the file between markers
// lands where the markers say, to a fraction of a millisecond.
#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/ClipTempo.h"
#include "daw/Exporter.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Tempo.h"
#include "daw/ClipStretch.h"
#include "daw/WarpMarkers.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;

    juce::File writeWav (const juce::File& file, const juce::AudioBuffer<float>& b)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        return file;
    }

    /** 1 ms clicks every `every` seconds, `seconds` long. */
    juce::AudioBuffer<float> clicks (double seconds, double every)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        b.clear();
        for (double t = 0.0; t < seconds - 1.0e-9; t += every)
            for (int i = 0; i < 48; ++i)
                b.setSample (0, (int) (t * rate) + i, 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * i / rate));
        return b;
    }

    /** Where the clicks in channel 0 start, in seconds: each where the level first passes 0.3. */
    std::vector<double> onsets (const juce::AudioBuffer<float>& audio)
    {
        std::vector<double> found;
        for (int i = 0; i < audio.getNumSamples(); ++i)
            if (std::abs (audio.getSample (0, i)) > 0.3f)
            {
                found.push_back (i / rate);
                i += (int) (0.1 * rate);
            }
        return found;
    }

    juce::String text (const std::vector<double>& times)
    {
        juce::StringArray s;
        for (auto t : times)
            s.add (juce::String (t, 4));
        return s.joinIntoString (" ");
    }

    /** "same" if each click is within 3 ms of `expected`, else what was found. */
    juce::String clicksAt (const std::vector<double>& found, std::vector<double> expected)
    {
        bool same = found.size() == expected.size();
        for (size_t i = 0; same && i < expected.size(); ++i)
            same = std::abs (found[i] - expected[i]) < 0.003;
        return same ? "same" : text (found) + " (wanted " + text (expected) + ")";
    }

    /** Where each click of a file with clicks every `every` s lands once warped by `markers`
        (source -> clip seconds, in order, from 0 -> 0): the map between them, linear. */
    std::vector<double> warped (std::vector<std::pair<double, double>> markers, double every, double length)
    {
        std::vector<double> out;
        for (double src = 0.0; src < length - 1.0e-9; src += every)
            for (size_t i = 1; i < markers.size(); ++i)
                if (src < markers[i].first)
                {
                    const auto [s0, w0] = markers[i - 1];
                    const auto [s1, w1] = markers[i];
                    out.push_back (w0 + (src - s0) * (w1 - w0) / (s1 - s0));
                    break;
                }
        return out;
    }

    juce::AudioBuffer<float> tone (double seconds, double hz)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
        return b;
    }

    /** The tone's frequency between `from` and `to` seconds, from its rising zero crossings. */
    double frequency (const juce::AudioBuffer<float>& audio, double from, double to)
    {
        double first = -1.0, last = -1.0;
        int crossings = 0;
        for (int i = (int) (from * rate) + 1; i < (int) (to * rate) && i < audio.getNumSamples(); ++i)
        {
            const auto a = audio.getSample (0, i - 1), b = audio.getSample (0, i);
            if (a < 0.0f && b >= 0.0f)
            {
                const auto at = (i - 1 + a / (a - b)) / rate;
                if (first < 0.0) first = at;
                else ++crossings;
                last = at;
            }
        }
        return crossings > 0 ? crossings / (last - first) : 0.0;
    }

    tracktion::TimePosition at (double seconds) { return tracktion::TimePosition::fromSeconds (seconds); }

    /** Warp time on, the clip following the song's tempo at the song's 120 BPM: the only clips
        Tracktion warps. With warp time on it plays in real time by itself (patch 0007: its
        rendered copy ignores the markers). */
    te::WarpTimeManager& warpOn (te::WaveAudioClip& clip)
    {
        REQUIRE (cliptempo::setFollows (clip, true, 120.0).isEmpty());
        CHECK (clip.canUseProxy());
        clip.setWarpTime (true);
        CHECK_FALSE (clip.canUseProxy());
        return clip.getWarpTimeManager();
    }

    /** A song at 120 BPM with one track playing `audio` from 0 as recorded. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::WaveAudioClip* clip = nullptr;

        explicit Song (const juce::AudioBuffer<float>& audio)
        {
            auto& edit = song->getEdit();
            tempo::setBpm (edit, 0, 120.0);
            auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            const auto file = writeWav (temp.dir.getChildFile ("audio.wav"), audio);
            const tracktion::TimeRange range { {}, tracktion::TimePosition::fromSeconds (audio.getNumSamples() / rate) };
            clip = track->insertWaveClip ("Audio", file, { range, {} }, false).get();
            REQUIRE (clip != nullptr);
            playAsRecorded (*clip, range);
        }

        juce::AudioBuffer<float> render()
        {
            REQUIRE (waitFor ([&] { return clipedits::playbackCopiesReady (song->getEdit()); }, 30000));
            const auto out = temp.dir.getChildFile ("out.wav");
            out.deleteFile();
            Exporter exporter;
            Exporter::Settings settings;
            settings.bitDepth = 32;
            settings.sampleRate = rate;
            settings.tailSeconds = 0.0;
            bool done = false;
            juce::File written;
            exporter.start (song->getEdit(), settings, out, [] (float) {}, [&] (juce::Result r, juce::File f) { CHECK_MESSAGE (r.wasOk(), r.getErrorMessage()); written = f; done = true; });
            REQUIRE (waitFor ([&] { return done; }, 30000));
            return readAudio (written);
        }
    };
}

TEST_CASE ("warp: a marker pulls a click track's clicks to where it says, before and after it")
{
    Song s (clicks (4.0, 0.5));
    auto& warp = warpOn (*s.clip);
    CHECK (warp.getMarkers().size() == 2); // the file's start and end, where they were
    CHECK (clicksAt (onsets (s.render()), { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 }) == "same");

    // The file's 1.0 s at 1.5 s: before it plays at 2/3 speed, after it at 1.2. Adding the
    // marker is enough (Tracktion only noticed a marker moving: patch 0007).
    warp.insertMarker ({ at (1.0), at (1.5) });
    CHECK (clicksAt (onsets (s.render()), warped ({ { 0, 0 }, { 1, 1.5 }, { 4, 4 } }, 0.5, 4.0)) == "same");

    // Moved to 0.5 s: double speed, then 6/7.
    warp.moveMarker (1, at (0.5));
    CHECK (clicksAt (onsets (s.render()), warped ({ { 0, 0 }, { 1, 0.5 }, { 4, 4 } }, 0.5, 4.0)) == "same");

    // Removed: as recorded again.
    warp.removeMarker (1);
    CHECK (clicksAt (onsets (s.render()), { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 }) == "same");
}

TEST_CASE ("warp: several markers, each stretch of the file between two lands between them")
{
    Song s (clicks (8.0, 0.25));
    auto& warp = warpOn (*s.clip);
    // A loose loop pulled straight: hits early, late, early.
    warp.insertMarker ({ at (2.0), at (2.2) });
    warp.insertMarker ({ at (4.0), at (3.7) });
    warp.insertMarker ({ at (6.0), at (6.4) });
    const auto expected = warped ({ { 0, 0 }, { 2, 2.2 }, { 4, 3.7 }, { 6, 6.4 }, { 8, 8 } }, 0.25, 8.0);
    const auto found = onsets (s.render());
    double worst = 0.0;
    for (size_t i = 0; i < std::min (found.size(), expected.size()); ++i)
        worst = std::max (worst, std::abs (found[i] - expected[i]));
    MESSAGE ("worst click off its place: " << worst * 1000.0 << " ms");
    CHECK (found.size() == expected.size());
    CHECK (worst < 0.003);
}

TEST_CASE ("warp: a clip whose start is trimmed starts in the middle of a warped stretch, in place")
{
    // Playback then starts with a jump into the file (patch 0007 primes the stretcher there).
    Song s (clicks (4.0, 0.5));
    auto& warp = warpOn (*s.clip);
    warp.insertMarker ({ at (1.0), at (1.5) });
    s.clip->setStart (at (0.6), true, false); // the first 0.6 s trimmed away, the rest in place
    // Each warped click, from the clip's new start (0.6 s into the warped clip, at 0.6 s).
    std::vector<double> expected;
    for (auto t : warped ({ { 0, 0 }, { 1, 1.5 }, { 4, 4 } }, 0.5, 4.0))
        if (t >= 0.6 - 1.0e-9)
            expected.push_back (t);
    CHECK (clicksAt (onsets (s.render()), expected) == "same");
}

TEST_CASE ("warp: a tone keeps its pitch through a warped stretch")
{
    Song s (tone (4.0, 440.0));
    auto& warp = warpOn (*s.clip);
    warp.insertMarker ({ at (2.0), at (3.0) }); // 2/3 speed, then double speed
    const auto audio = s.render();
    for (auto [from, to] : { std::pair { 0.5, 2.5 }, std::pair { 3.1, 3.9 } })
    {
        const auto hz = frequency (audio, from, to);
        MESSAGE (from << "-" << to << " s: " << hz << " Hz");
        CHECK (std::abs (1200.0 * std::log2 (hz / 440.0)) < 10.0); // Signalsmith: a few cents sharp
    }
}

// ---- daw/WarpMarkers: the rules Label adds -------------------------------------------------------

TEST_CASE ("warp markers: the first one warps the clip without changing how it sounds, at the clip's speed")
{
    // A clip at half speed, not following the tempo: the first marker turns Follow Tempo on at
    // the own tempo that keeps half speed (240 in a 120 song), so its clicks stay where they were.
    Song s (clicks (2.0, 0.5));
    REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
    const auto before = onsets (s.render());
    CHECK (before.size() == 4);
    CHECK_FALSE (warp::isOn (*s.clip));
    CHECK_FALSE (s.clip->getWarpTime());
    CHECK (s.clip->state.getChildWithName (te::IDs::WARPTIME).isValid() == false); // asking made nothing

    const auto added = warp::add (*s.clip, 1.0);
    REQUIRE (std::holds_alternative<int> (added));
    CHECK (std::get<int> (added) == 0);
    CHECK (warp::isOn (*s.clip));
    CHECK (cliptempo::follows (*s.clip));
    CHECK (cliptempo::bpmOf (*s.clip) == doctest::Approx (240.0)); // its file played at 240 in a 120 song: half speed
    REQUIRE (warp::markersOf (*s.clip).size() == 1);
    CHECK (warp::markersOf (*s.clip)[0].source == doctest::Approx (1.0));
    CHECK (warp::markersOf (*s.clip)[0].at == doctest::Approx (1.0));
    std::vector<double> same (before.begin(), before.end());
    CHECK (clicksAt (onsets (s.render()), same) == "same");
}

TEST_CASE ("warp markers: a move stays between its neighbours, within the speeds a stretch can play at")
{
    Song s (clicks (4.0, 0.5));
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 1.0)));
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 3.0)));
    REQUIRE (warp::markersOf (*s.clip).size() == 2);

    CHECK (warp::move (*s.clip, 0, 1.5) == doctest::Approx (1.5));
    // Far right: the stretch after it (2 s of file, from 1.5 toward the next at 3.0) can't play
    // faster than 4x, so it stops at 3.0 - 2 / 4 = 2.5.
    CHECK (warp::move (*s.clip, 0, 9.0) == doctest::Approx (2.5));
    // Far left: the first second of the file can't play faster than 4x: 0.25.
    CHECK (warp::move (*s.clip, 0, -5.0) == doctest::Approx (0.25));
    CHECK (warp::atOf (*s.clip, 1.0) == doctest::Approx (0.25));
    CHECK (warp::atOf (*s.clip, 0.5) == doctest::Approx (0.125)); // halfway, warped

    // Refusals: on top of another, at the ends, a reversed clip.
    CHECK (std::holds_alternative<juce::String> (warp::add (*s.clip, 1.005)));
    CHECK (warp::checkAdd (*s.clip, 0.0).isNotEmpty());
    CHECK (warp::checkAdd (*s.clip, 4.0).isNotEmpty());
    CHECK (warp::checkAdd (*s.clip, 2.0).isEmpty());
}

TEST_CASE ("warp markers: removing the last one unwarps the clip; restore puts saved ones back")
{
    Song s (clicks (4.0, 0.5));
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 1.0)));
    warp::move (*s.clip, 0, 1.5);
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 2.0)));
    CHECK (warp::markersOf (*s.clip).size() == 2);
    warp::remove (*s.clip, 1);
    CHECK (warp::isOn (*s.clip));
    warp::remove (*s.clip, 0);
    CHECK_FALSE (warp::isOn (*s.clip));
    CHECK_FALSE (s.clip->getWarpTime());
    CHECK (cliptempo::follows (*s.clip)); // it still follows the tempo, as it did once warped
    CHECK (clicksAt (onsets (s.render()), { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 }) == "same");

    // Restore: markers out of order or out of the file are left out.
    Song t (clicks (4.0, 0.5));
    REQUIRE (cliptempo::setFollows (*t.clip, true, 120.0).isEmpty());
    warp::restore (*t.clip, { { 1.0, 1.5 }, { 0.8, 2.0 }, { 3.0, 3.2 }, { 9.0, 9.0 } });
    const auto markers = warp::markersOf (*t.clip);
    REQUIRE (markers.size() == 2);
    CHECK (markers[0].at == doctest::Approx (1.5));
    CHECK (markers[1].source == doctest::Approx (3.0));
    CHECK (clicksAt (onsets (t.render()), warped ({ { 0, 0 }, { 1, 1.5 }, { 3, 3.2 }, { 4, 4 } }, 0.5, 4.0)) == "same");
}

TEST_CASE ("warp markers: a saved song keeps them, and plays them; a format 13 song opens unwarped")
{
    Song s (clicks (4.0, 0.5));
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 1.0)));
    warp::move (*s.clip, 0, 1.5);

    const auto json = format::write (s.song->getEdit(), s.temp.dir);
    CHECK ((int) json["version"] >= 14); // warp markers came in format 14
    const auto& saved = json["tracks"][0]["clips"][0];
    REQUIRE (saved["warp"].isArray());
    CHECK (saved["warp"].size() == 1);
    CHECK ((double) saved["warp"][0][0] == doctest::Approx (1.0));
    CHECK ((double) saved["warp"][0][1] == doctest::Approx (1.5));

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), s.temp.dir, warnings).wasOk());
    CHECK (warnings.isEmpty());
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    REQUIRE (warp::markersOf (*clip).size() == 1);
    CHECK (warp::markersOf (*clip)[0].at == doctest::Approx (1.5));
    s.song = std::move (reopened);
    s.clip = clip;
    CHECK (clicksAt (onsets (s.render()), warped ({ { 0, 0 }, { 1, 1.5 }, { 4, 4 } }, 0.5, 4.0)) == "same");

    // A plain clip saves none.
    Song plain (clicks (1.0, 0.5));
    CHECK_FALSE (format::write (plain.song->getEdit(), plain.temp.dir)["tracks"][0]["clips"][0].hasProperty ("warp"));

    // Format 13 (before warp markers) opens as it was.
    auto older = json.clone();
    older.getDynamicObject()->setProperty ("version", 13);
    older["tracks"][0]["clips"][0].getDynamicObject()->removeProperty ("warp");
    auto opened = Project::createUntitled (engine());
    REQUIRE (format::read (older, opened->getEdit(), s.temp.dir, warnings).wasOk());
    auto* unwarped = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (opened->getEdit())[0]->getClips()[0]);
    REQUIRE (unwarped != nullptr);
    CHECK_FALSE (warp::isOn (*unwarped));
}

TEST_CASE ("warp: a warped clip plays in place at any speed, from its start and from a trimmed start")
{
    // A warped clip plays in real time, through Tracktion's tempo stretcher too. That stretcher
    // primed at speed 1 and took the clip's speed a stretcher's latency later: clicks 94 ms early
    // at half speed, 47 ms late at double (patch 0007). No markers moved here: only that.
    for (double bpm : { 240.0, 60.0, 100.0 })
    {
        Song s (clicks (2.0, 0.5));
        REQUIRE (cliptempo::setFollows (*s.clip, true, bpm).isEmpty());
        s.clip->setWarpTime (true);
        std::vector<double> expected;
        for (double t = 0.0; t < 2.0 - 1.0e-9; t += 0.5)
            expected.push_back (t * bpm / 120.0);
        CHECK_MESSAGE (clicksAt (onsets (s.render()), expected) == "same", "own tempo " << bpm);

        s.clip->setStart (at (0.3), true, false); // a jump into the file
        std::vector<double> later;
        for (auto t : expected)
            if (t >= 0.3)
                later.push_back (t);
        CHECK_MESSAGE (clicksAt (onsets (s.render()), later) == "same", "own tempo " << bpm << ", trimmed");
    }
}

TEST_CASE ("warp: markers in a song at another tempo: both stretches land")
{
    // A 120 BPM loop in a 100 BPM song, its file's 1.0 s pinned to 1.5 s: each click lands where
    // the markers put it, then 120 / 100 later on the timeline.
    Song s (clicks (4.0, 0.5));
    tempo::setBpm (s.song->getEdit(), 0, 100.0);
    auto& warp = warpOn (*s.clip);
    warp.insertMarker ({ at (1.0), at (1.5) });
    std::vector<double> expected;
    for (auto t : warped ({ { 0, 0 }, { 1, 1.5 }, { 4, 4 } }, 0.5, 4.0))
        expected.push_back (t * 120.0 / 100.0);
    CHECK (clicksAt (onsets (s.render()), expected) == "same");
}

TEST_CASE ("warp: a tempo change inside a clip that follows the tempo: it speeds up there, without a skip")
{
    // The tempo steps from 120 to 160 BPM at 2 s (beat 4). A clip following the tempo at 120
    // plays its file a third faster from there: played from its rendered copy (Follow Tempo
    // alone), and in real time (warp time on, patch 0007). In real time the stretcher still holds
    // its latency's worth at the old speed; patch 0007 then catches up smoothly. Made up within
    // one 256-frame chunk, it skipped about 30 ms of the file at once.
    for (const bool warped : { false, true })
    {
        CAPTURE (warped);
        Song s (clicks (6.0, 0.15)); // 0.1125 s apart at 160 (onsets() skips 0.1 s after each)
        REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
        if (warped)
            s.clip->setWarpTime (true);
        REQUIRE (tempo::add (s.song->getEdit(), 4.0, 160.0).isEmpty());
        CHECK (s.song->getEdit().tempoSequence.getBpmAt (at (3.0)) == doctest::Approx (160.0));

        const auto found = onsets (s.render());
        std::vector<double> expected;
        for (double src = 0.0; src < 6.0 - 1.0e-9; src += 0.15)
            expected.push_back (src < 2.0 ? src : 2.0 + (src - 2.0) * 120.0 / 160.0);
        REQUIRE_MESSAGE (found.size() == expected.size(), text (found));

        // Speed between each two clicks: never past the new speed by more than a quarter.
        double fastest = 0.0;
        for (size_t i = 1; i < found.size(); ++i)
            fastest = std::max (fastest, 0.15 / (found[i] - found[i - 1]));
        MESSAGE ("fastest between two clicks: " << fastest << "x (the new speed: " << 160.0 / 120.0 << "x)");
        CHECK_MESSAGE (fastest < (160.0 / 120.0) * 1.25, text (found));

        // Before the change, and once caught up (0.5 s after it), on the beat.
        for (size_t i = 0; i < found.size(); ++i)
            if (expected[i] < 2.0 || expected[i] > 2.5)
                CHECK_MESSAGE (std::abs (found[i] - expected[i]) < 0.003, "click " << i << " at " << found[i] << ", wanted " << expected[i]);
    }
}

TEST_CASE ("warp markers: the first one undone, the next one warps the clip again")
{
    // Tracktion keeps a clip's warp manager for the clip's life, and made its state through the
    // undo manager the first time it was asked for: an undo took that state away under it, and the
    // next marker went into a list no longer in the clip (no ends, nothing played or saved).
    Song s (clicks (4.0, 0.5));
    auto& undo = s.song->getEdit().getUndoManager();
    undo.beginNewTransaction();
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 1.0)));
    undo.beginNewTransaction();
    REQUIRE (undo.undo());
    CHECK_FALSE (warp::isOn (*s.clip));
    CHECK_FALSE (s.clip->getWarpTime());

    undo.beginNewTransaction();
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 1.0)));
    warp::move (*s.clip, 0, 1.5);
    CHECK (warp::isOn (*s.clip));
    REQUIRE (warp::markersOf (*s.clip).size() == 1);
    CHECK (warp::markersOf (*s.clip)[0].at == doctest::Approx (1.5));
    CHECK (s.clip->getWarpTimeManager().getMarkers().size() == 3); // the file's ends and the marker
    CHECK (clicksAt (onsets (s.render()), warped ({ { 0, 0 }, { 1, 1.5 }, { 4, 4 } }, 0.5, 4.0)) == "same");

    // Undo and redo the lot.
    undo.beginNewTransaction();
    REQUIRE (undo.undo());
    CHECK_FALSE (warp::isOn (*s.clip));
    REQUIRE (undo.redo());
    CHECK (warp::markersOf (*s.clip).size() == 1);
}

TEST_CASE ("warp markers: a song opened while a warped clip's file is missing keeps its markers")
{
    // Read with no file, the markers would all be "outside the file" (its length reads 0) and the
    // next save, the autosave too, would lose them for good.
    Song s (clicks (4.0, 0.5));
    REQUIRE (std::holds_alternative<int> (warp::add (*s.clip, 1.0)));
    warp::move (*s.clip, 0, 1.5);
    const auto json = format::write (s.song->getEdit(), s.temp.dir);

    TempFolder elsewhere;
    auto moved = json.clone();
    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (s.temp.dir.getChildFile ("audio.wav").moveFileTo (elsewhere.dir.getChildFile ("audio.wav")));
    REQUIRE (format::read (moved, reopened->getEdit(), s.temp.dir, warnings).wasOk());
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    CHECK_FALSE (warp::isOn (*clip)); // nothing to warp

    const auto saved = format::write (reopened->getEdit(), s.temp.dir)["tracks"][0]["clips"][0]["warp"];
    REQUIRE (saved.isArray());
    REQUIRE (saved.size() == 1);
    CHECK ((double) saved[0][0] == doctest::Approx (1.0));
    CHECK ((double) saved[0][1] == doctest::Approx (1.5));

    // The file back: the next opening warps it again.
    REQUIRE (elsewhere.dir.getChildFile ("audio.wav").moveFileTo (s.temp.dir.getChildFile ("audio.wav")));
    auto again = Project::createUntitled (engine());
    REQUIRE (format::read (format::write (reopened->getEdit(), s.temp.dir), again->getEdit(), s.temp.dir, warnings).wasOk());
    auto* back = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (again->getEdit())[0]->getClips()[0]);
    REQUIRE (back != nullptr);
    REQUIRE (warp::markersOf (*back).size() == 1);
    CHECK (warp::markersOf (*back)[0].at == doctest::Approx (1.5));
}

TEST_CASE ("warp markers: restore leaves out a marker that would play a stretch too fast or slow")
{
    Song s (clicks (4.0, 0.5));
    REQUIRE (cliptempo::setFollows (*s.clip, true, 120.0).isEmpty());
    // The file's first second over 0.1 s would play at 10x, past 4x: that marker is left out (a
    // hand-edited song, or one an agent wrote), the other kept.
    const auto left = warp::restore (*s.clip, { { 1.0, 0.1 }, { 2.0, 2.0 } });
    CHECK (left == 1);
    REQUIRE (warp::markersOf (*s.clip).size() == 1);
    CHECK (warp::markersOf (*s.clip)[0].source == doctest::Approx (2.0));
}
