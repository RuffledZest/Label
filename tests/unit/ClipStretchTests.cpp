// Stretch and pitch per audio clip (time and pitch, step 3: docs/plan-time.md, daw/ClipStretch):
// a clip plays its file faster or slower at the same pitch, or higher or lower at the same length.
#include "TestHelpers.h"
#include "daw/ClipEdits.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/Exporter.h"
#include "daw/PlainAudio.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Takes.h"
#include "daw/Tempo.h"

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

    juce::AudioBuffer<float> tone (double seconds, double hz)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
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

    /** "0.000 1.000 ..." if every click is within 3 ms of `expected`, else the clicks found. */
    juce::String clicksAt (const std::vector<double>& found, std::initializer_list<double> expected)
    {
        juce::StringArray text;
        bool same = found.size() == expected.size();
        size_t i = 0;
        for (auto t : expected)
        {
            same = same && std::abs (found[i] - t) < 0.003;
            ++i;
        }
        for (auto t : same ? std::vector<double> (expected) : found)
            text.add (juce::String (t, 3));
        return text.joinIntoString (" ");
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
                const auto at = (i - 1 + a / (a - b)) / rate; // between the two samples
                if (first < 0.0) first = at;
                else ++crossings;
                last = at;
            }
        }
        return crossings > 0 ? crossings / (last - first) : 0.0;
    }

    /** How far `hz` is from `want`, in cents (hundredths of a semitone). */
    double centsOff (double hz, double want)
    {
        return 1200.0 * std::log2 (hz / want);
    }

    /** Signalsmith Stretch shifts a pure tone a few cents sharp (1-8 measured, more for low
        tones: its phase prediction interpolates between FFT bins); a semitone is 100. */
    constexpr double pitchToleranceCents = 10.0;

    /** A song at 120 BPM with one track playing `audio` from 0 as recorded. */
    struct Song
    {
        TempFolder temp;
        std::unique_ptr<Project> song = Project::createUntitled (engine());
        te::WaveAudioClip* clip = nullptr;

        explicit Song (const juce::AudioBuffer<float>& audio, double bpm = 120.0)
        {
            auto& edit = song->getEdit();
            tempo::setBpm (edit, 0, bpm);
            auto* track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr).get();
            const auto file = writeWav (temp.dir.getChildFile ("audio.wav"), audio);
            const tracktion::TimeRange range { {}, tracktion::TimePosition::fromSeconds (audio.getNumSamples() / rate) };
            clip = track->insertWaveClip ("Audio", file, { range, {} }, false).get();
            REQUIRE (clip != nullptr);
            playAsRecorded (*clip, range);
        }

        double start() const  { return clip->getPosition().getStart().inSeconds(); }
        double length() const { return clip->getPosition().getLength().inSeconds(); }
        double offset() const { return clip->getPosition().getOffset().inSeconds(); }

        /** Waits for the stretched copy (made in the background) and exports the song. */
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

TEST_CASE ("clip stretch: at half speed a clip lasts twice as long, its clicks twice as far apart, its tone at the same pitch")
{
    Song s (clicks (2.0, 0.5));
    REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
    CHECK (clipstretch::speedOf (*s.clip) == doctest::Approx (0.5));
    CHECK (cliptempo::speedOf (*s.clip) == doctest::Approx (0.5)); // what trims and waveforms use
    CHECK (s.length() == doctest::Approx (4.0));
    CHECK (clicksAt (onsets (s.render()), { 0.0, 1.0, 2.0, 3.0 }) == "0.000 1.000 2.000 3.000");

    REQUIRE (clipstretch::setSpeed (*s.clip, 2.0).isEmpty());
    CHECK (s.length() == doctest::Approx (1.0));
    CHECK (clicksAt (onsets (s.render()), { 0.0, 0.25, 0.5, 0.75 }) == "0.000 0.250 0.500 0.750");

    // The same pitch: a 440 Hz tone at half speed is still 440 Hz (not 220, as a tape would play it).
    Song t (tone (2.0, 440.0));
    REQUIRE (clipstretch::setSpeed (*t.clip, 0.5).isEmpty());
    const auto slow = t.render();
    CHECK (std::abs (centsOff (frequency (slow, 1.0, 3.0), 440.0)) < pitchToleranceCents);

    // Out of range, and back to 1.
    CHECK (clipstretch::setSpeed (*t.clip, 0.1).isNotEmpty());
    CHECK (clipstretch::setSpeed (*t.clip, 5.0).isNotEmpty());
    REQUIRE (clipstretch::setSpeed (*t.clip, 1.0).isEmpty());
    CHECK (t.length() == doctest::Approx (2.0));
}

TEST_CASE ("clip stretch: dragging an edge stretches the part of the file the clip plays over the new range")
{
    // A 2 s file with clicks every 0.5 s, trimmed to play 0.5-2.0 s of it, from 1 s on the timeline.
    Song s (clicks (2.0, 0.5));
    s.clip->setPosition ({ { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (2.5) }, tracktion::TimeDuration::fromSeconds (0.5) });

    // Its end dragged from 2.5 to 4.0: 1.5 s of file over 3 s, half speed; the offset doubles.
    REQUIRE (clipstretch::stretchTo (*s.clip, { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (4.0) }).isEmpty());
    CHECK (clipstretch::speedOf (*s.clip) == doctest::Approx (0.5));
    CHECK (s.start() == doctest::Approx (1.0));
    CHECK (s.length() == doctest::Approx (3.0));
    CHECK (s.offset() == doctest::Approx (1.0));
    // The file's clicks at 0.5, 1.0, 1.5 s, now at 1 + 0, 1 + 1, 1 + 2 on the timeline.
    CHECK (clicksAt (onsets (s.render()), { 1.0, 2.0, 3.0 }) == "1.000 2.000 3.000");

    // Its start dragged from 1 to 2.5 (the end stays at 4): 1.5 s of file over 1.5 s, speed 1.
    REQUIRE (clipstretch::stretchTo (*s.clip, { tracktion::TimePosition::fromSeconds (2.5), tracktion::TimePosition::fromSeconds (4.0) }).isEmpty());
    CHECK (clipstretch::speedOf (*s.clip) == doctest::Approx (1.0));
    CHECK (s.start() == doctest::Approx (2.5));
    CHECK (s.offset() == doctest::Approx (0.5));
    CHECK (clicksAt (onsets (s.render()), { 2.5, 3.0, 3.5 }) == "2.500 3.000 3.500");

    // Too far: past 4x either way is refused, and nothing changes.
    CHECK (clipstretch::stretchTo (*s.clip, { tracktion::TimePosition::fromSeconds (2.5), tracktion::TimePosition::fromSeconds (2.6) }).isNotEmpty());
    CHECK (s.length() == doctest::Approx (1.5));

    // A clip that follows the tempo: stretching it sets its own tempo (twice as long = played at twice the tempo).
    Song f (clicks (2.0, 0.5));
    REQUIRE (cliptempo::setFollows (*f.clip, true, 120.0).isEmpty());
    REQUIRE (clipstretch::stretchTo (*f.clip, { {}, tracktion::TimePosition::fromSeconds (4.0) }).isEmpty());
    CHECK (cliptempo::follows (*f.clip));
    CHECK (cliptempo::bpmOf (*f.clip) == doctest::Approx (240.0));
    CHECK (f.length() == doctest::Approx (4.0));
    CHECK (clicksAt (onsets (f.render()), { 0.0, 1.0, 2.0, 3.0 }) == "0.000 1.000 2.000 3.000");
    CHECK (clipstretch::setSpeed (*f.clip, 0.5).isNotEmpty()); // its speed comes from the tempo
}

TEST_CASE ("clip pitch: an octave up doubles a tone at the same length; cents move it a fraction of a semitone")
{
    Song s (tone (2.0, 440.0));
    REQUIRE (clipstretch::setPitch (*s.clip, 12.0).isEmpty());
    CHECK (clipstretch::pitchOf (*s.clip) == doctest::Approx (12.0));
    CHECK (s.length() == doctest::Approx (2.0));
    const auto octave = centsOff (frequency (s.render(), 0.5, 1.5), 880.0);
    MESSAGE ("+12 st: " << octave << " cents off");
    CHECK (std::abs (octave) < pitchToleranceCents);

    // -3 semitones and 50 cents: 440 * 2^(-3.5/12) = 359.5 Hz (-3 alone would be 370.0, -4 349.2).
    REQUIRE (clipstretch::setPitch (*s.clip, -3.5).isEmpty());
    const auto fraction = centsOff (frequency (s.render(), 0.5, 1.5), 440.0 * std::pow (2.0, -3.5 / 12.0));
    MESSAGE ("-3.5 st: " << fraction << " cents off");
    CHECK (std::abs (fraction) < pitchToleranceCents);

    // With a speed too: half speed and up a fifth.
    REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
    REQUIRE (clipstretch::setPitch (*s.clip, 7.0).isEmpty());
    CHECK (s.length() == doctest::Approx (4.0));
    CHECK (std::abs (centsOff (frequency (s.render(), 1.0, 3.0), 440.0 * std::pow (2.0, 7.0 / 12.0))) < pitchToleranceCents);

    CHECK (clipstretch::setPitch (*s.clip, 25.0).isNotEmpty());
    CHECK (clipstretch::pitchOf (*s.clip) == doctest::Approx (7.0));
}

TEST_CASE ("clip stretch: following the tempo keeps a stretched clip's sound; Faster quality; a saved song keeps it all")
{
    // At half speed in a 120 BPM song, a clip follows at 240 (its file taken as played twice as fast).
    Song s (clicks (2.0, 0.5));
    REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
    REQUIRE (cliptempo::setFollows (*s.clip, true).isEmpty());
    CHECK (cliptempo::bpmOf (*s.clip) == doctest::Approx (240.0));
    CHECK (s.length() == doctest::Approx (4.0));
    CHECK (clicksAt (onsets (s.render()), { 0.0, 1.0, 2.0, 3.0 }) == "0.000 1.000 2.000 3.000");
    // Played as recorded again: its own speed is gone.
    REQUIRE (cliptempo::setFollows (*s.clip, false).isEmpty());
    CHECK (clipstretch::speedOf (*s.clip) == doctest::Approx (1.0));
    CHECK (s.length() == doctest::Approx (2.0));

    // Faster: Signalsmith's cheaper preset, still on time.
    REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
    REQUIRE (clipstretch::setPitch (*s.clip, -2.25).isEmpty());
    clipstretch::setQuality (*s.clip, clipstretch::Quality::faster);
    CHECK (s.clip->getTimeStretchMode() == te::TimeStretcher::signalsmithCheaper);
    CHECK (clicksAt (onsets (s.render()), { 0.0, 1.0, 2.0, 3.0 }) == "0.000 1.000 2.000 3.000");

    // Saved and opened again.
    const auto json = format::write (s.song->getEdit(), s.temp.dir);
    const auto& saved = json["tracks"][0]["clips"][0];
    CHECK ((double) saved["speed"] == doctest::Approx (0.5));
    CHECK ((double) saved["pitch"] == doctest::Approx (-2.25));
    CHECK (saved["stretchQuality"].toString() == "faster");

    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), s.temp.dir, warnings).wasOk());
    CHECK (warnings.isEmpty());
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (reopened->getEdit())[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    CHECK (clipstretch::speedOf (*clip) == doctest::Approx (0.5));
    CHECK (clipstretch::pitchOf (*clip) == doctest::Approx (-2.25));
    CHECK (clipstretch::qualityOf (*clip) == clipstretch::Quality::faster);
    CHECK (clip->getPosition().getLength().inSeconds() == doctest::Approx (4.0));
    CHECK (clip->getPosition().getOffset().inSeconds() == doctest::Approx (0.0));

    // A plain clip saves none of it.
    Song plain (clicks (1.0, 0.5));
    const auto plainJson = format::write (plain.song->getEdit(), plain.temp.dir)["tracks"][0]["clips"][0];
    CHECK_FALSE (plainJson.hasProperty ("speed"));
    CHECK_FALSE (plainJson.hasProperty ("pitch"));
    CHECK_FALSE (plainJson.hasProperty ("stretchQuality"));

    // A song from before this step (format 12) opens as it was.
    auto older = json.clone();
    older.getDynamicObject()->setProperty ("version", 12);
    for (auto key : { "speed", "pitch", "stretchQuality" })
        older["tracks"][0]["clips"][0].getDynamicObject()->removeProperty (key);
    older["tracks"][0]["clips"][0].getDynamicObject()->setProperty ("length", 2.0);
    auto opened = Project::createUntitled (engine());
    REQUIRE (format::read (older, opened->getEdit(), s.temp.dir, warnings).wasOk());
    auto* asRecorded = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (opened->getEdit())[0]->getClips()[0]);
    REQUIRE (asRecorded != nullptr);
    CHECK (clipstretch::speedOf (*asRecorded) == doctest::Approx (1.0));
    CHECK (clipstretch::pitchOf (*asRecorded) == doctest::Approx (0.0));
}

TEST_CASE ("clip stretch: a reversed clip at half speed plays its file backwards, stretched")
{
    // Clicks at 0 and 0.5 in a 1 s file: reversed, they end 0.5 s and 0 s before its end (0.5 and 1.0,
    // less the click's 1 ms); at half speed, 1.0 and 2.0.
    Song s (clicks (1.0, 0.5));
    REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
    s.clip->setIsReversed (true);
    CHECK (s.length() == doctest::Approx (2.0));
    CHECK (clicksAt (onsets (s.render()), { 0.998, 1.998 }) == "0.998 1.998");
}


TEST_CASE ("clip stretch: recording over a stretched, pitched clip keeps it playing as it did, as a take")
{
    // At half speed and up 2 semitones it plays its clicks at 0, 1, 2 and 3 s; a recording punches
    // in at 2.8-3.5 s (silence), so the comp plays the old take's clicks at 0, 1 and 2.
    Song s (clicks (2.0, 0.5));
    REQUIRE (clipstretch::setSpeed (*s.clip, 0.5).isEmpty());
    REQUIRE (clipstretch::setPitch (*s.clip, 2.0).isEmpty());
    clipstretch::setQuality (*s.clip, clipstretch::Quality::faster);

    juce::AudioBuffer<float> silence (1, (int) (0.7 * rate));
    silence.clear();
    auto& track = *te::getAudioTracks (s.song->getEdit())[0];
    const auto file = writeWav (s.temp.dir.getChildFile ("punch.wav"), silence);
    const tracktion::TimeRange punch { tracktion::TimePosition::fromSeconds (2.8), tracktion::TimePosition::fromSeconds (3.5) };
    auto punched = track.insertWaveClip ("Punch", file, { punch, {} }, false);
    REQUIRE (punched != nullptr);
    playAsRecorded (*punched, punch);
    const auto id = takes::addRecording (track, *punched, nullptr);
    REQUIRE (id.isNotEmpty());

    const auto folder = takes::findFolder (s.song->getEdit(), id);
    REQUIRE (folder.has_value());
    const auto* old = folder->find (folder->comp.front().take);
    REQUIRE (old != nullptr);
    CHECK (old->speed == doctest::Approx (0.5));
    CHECK (old->pitch == doctest::Approx (2.0));
    CHECK (old->quality == "faster");

    // The clip that plays the old take's part has its speed, pitch and quality.
    te::WaveAudioClip* playing = nullptr;
    for (auto* clip : track.getClips())
        if (auto* w = dynamic_cast<te::WaveAudioClip*> (clip); w != nullptr && takes::folderIdOf (*w) == id && w->getPosition().getStart().inSeconds() < 0.01)
            playing = w;
    REQUIRE (playing != nullptr);
    CHECK (clipstretch::speedOf (*playing) == doctest::Approx (0.5));
    CHECK (clipstretch::pitchOf (*playing) == doctest::Approx (2.0));
    CHECK (clipstretch::qualityOf (*playing) == clipstretch::Quality::faster);
    CHECK (clicksAt (onsets (s.render()), { 0.0, 1.0, 2.0 }) == "0.000 1.000 2.000");

    // Saved and opened again, the take keeps them (the folder gets a new id there).
    const auto json = format::write (s.song->getEdit(), s.temp.dir);
    auto reopened = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (json, reopened->getEdit(), s.temp.dir, warnings).wasOk());
    const auto again = takes::foldersOf (*te::getAudioTracks (reopened->getEdit())[0]);
    REQUIRE (again.size() == 1);
    const auto* kept = again.front().find (old->id);
    REQUIRE (kept != nullptr);
    CHECK (kept->speed == doctest::Approx (0.5));
    CHECK (kept->pitch == doctest::Approx (2.0));
    CHECK (kept->quality == "faster");
}
