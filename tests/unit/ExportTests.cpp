#include "TestHelpers.h"
#include "daw/Exporter.h"
#include "daw/FlacTags.h"
#include "daw/Project.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Markers.h"
#include "daw/Sends.h"

using namespace label;
using namespace label::test;

namespace
{
    juce::File exportAndWait (Exporter& exporter, te::Edit& edit, const Exporter::Settings& s, const juce::File& dest)
    {
        bool done = false;
        juce::Result result = juce::Result::ok();
        juce::File written;
        float lastProgress = 0;

        exporter.start (edit, s, dest,
                        [&] (float p) { lastProgress = p; },
                        [&] (juce::Result r, juce::File f) { result = r; written = f; done = true; });

        REQUIRE (exporter.isBusy());
        REQUIRE (waitFor ([&] { return done; }, 30000));
        CHECK_MESSAGE (result.wasOk(), result.getErrorMessage());
        CHECK_FALSE (exporter.isBusy());
        juce::ignoreUnused (lastProgress);
        return written;
    }
}

TEST_CASE ("export settings are checked")
{
    Exporter::Settings s;
    CHECK (Exporter::validate (s).isEmpty());

    s.format = "ogg";
    CHECK (Exporter::validate (s).isNotEmpty());

    s = {};
    s.format = "mp3";
    CHECK (Exporter::canWriteMp3()); // libmp3lame.dll is copied next to the tests (cmake/lame)
    CHECK (Exporter::validate (s).isEmpty());
    s.mp3Kbps = 100;
    CHECK (Exporter::validate (s).contains ("bit rate"));
    s.mp3Kbps = 192;
    s.sampleRate = 96000;
    CHECK (Exporter::validate (s).contains ("48 kHz"));

    s = {};
    s.format = "flac";
    s.bitDepth = 32;
    CHECK (Exporter::validate (s).contains ("FLAC"));

    s = {};
    s.sampleRate = 8000;
    CHECK (Exporter::validate (s).isNotEmpty());
}

TEST_CASE ("exporting writes the song in the chosen format, with a tail")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0, 220.0, 0.5f) },
                                nullptr, tracktion::TimePosition::fromSeconds (0.5), errors).size() == 1);

    Exporter exporter;

    struct Case { const char* format; int bits; double rate; };
    for (const auto& c : { Case { "wav", 24, 48000.0 }, Case { "flac", 16, 44100.0 }, Case { "wav", 32, 96000.0 } })
    {
        CAPTURE (c.format);
        CAPTURE (c.bits);

        Exporter::Settings s;
        s.format = c.format;
        s.bitDepth = c.bits;
        s.sampleRate = c.rate;
        s.tailSeconds = 1.0;

        const auto file = exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile (juce::String ("song-") + juce::String (c.bits) + "." + c.format));
        REQUIRE (file.existsAsFile());

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        REQUIRE (reader != nullptr);

        CHECK (reader->sampleRate == c.rate);
        CHECK ((int) reader->bitsPerSample == c.bits);
        CHECK (reader->usesFloatingPointData == (c.bits == 32));

        // 0.5 s silence + 2 s tone + 1 s tail.
        const auto seconds = (double) reader->lengthInSamples / reader->sampleRate;
        CHECK (seconds == doctest::Approx (3.5).epsilon (0.03));

        const auto audio = readAudio (file);
        CHECK (audio.getMagnitude (0, audio.getNumSamples()) == doctest::Approx (0.5).epsilon (0.05));
    }

    SUBCASE ("re-exporting over an existing file replaces it cleanly (regression)")
    {
        const auto dest = temp.dir.getChildFile ("again.wav");
        Exporter::Settings big;
        big.bitDepth = 32;
        big.sampleRate = 96000;
        exportAndWait (exporter, song->getEdit(), big, dest);

        Exporter::Settings small;
        small.bitDepth = 16;
        small.sampleRate = 44100;
        exportAndWait (exporter, song->getEdit(), small, dest);

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (dest));
        REQUIRE (reader != nullptr);
        CHECK ((int) reader->bitsPerSample == 16);
        CHECK (reader->sampleRate == 44100.0);
        // 2.5 s song + 3 s default tail, 16-bit stereo: ~0.97 MB. Leftover 32-bit/96 kHz data would be ~4.2 MB.
        CHECK (dest.getSize() < 1100000);
    }
}

TEST_CASE ("a song can close while it's being exported: the render ends first, and its file goes")
{
    TempFolder temp;
    Exporter exporter;
    const auto file = temp.dir.getChildFile ("cut short.wav");
    bool done = false;

    for (int i = 0; i < 3; ++i)
    {
        auto song = Project::createUntitled (engine());
        juce::StringArray errors;
        REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Long.wav"), 60.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);

        exporter.start (song->getEdit(), {}, file, [] (float) {}, [&] (juce::Result, juce::File) { done = true; });
        CHECK (exporter.isBusy());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20 * i);

        exporter.stop();
        CHECK_FALSE (exporter.isBusy());
        song.reset();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50); // what was still on its way does nothing
        CHECK_FALSE (done);
        CHECK_FALSE (file.existsAsFile());
    }

    // And it can export again.
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Short.wav"), 1.0, 220.0, 0.5f) }, nullptr, {}, errors).size() == 1);
    CHECK (exportAndWait (exporter, song->getEdit(), {}, file).existsAsFile());
}

TEST_CASE ("exporting to MP3 (LAME): the song at the chosen bit rate, measured afterwards")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0, 220.0, 0.5f) },
                                nullptr, tracktion::TimePosition::fromSeconds (0.5), errors).size() == 1);

    Exporter exporter;
    Exporter::Settings s;
    s.format = "mp3";
    s.mp3Kbps = 192;
    s.sampleRate = 44100;
    s.tailSeconds = 1.0;

    const auto file = exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("song.mp3"));
    REQUIRE (file.existsAsFile());

    // About 192 kb/s for 3.5 s (0.5 s silence + 2 s tone + 1 s tail): ~84 kB, a tenth of the WAV.
    CHECK (file.getSize() > 60000);
    CHECK (file.getSize() < 110000);

    juce::AudioFormatManager formats;
    formats.registerBasicFormats(); // includes JUCE's MP3 reader (JUCE_USE_MP3AUDIOFORMAT)
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    REQUIRE (reader != nullptr);
    CHECK (reader->sampleRate == 44100.0);
    CHECK ((double) reader->lengthInSamples / reader->sampleRate == doctest::Approx (3.5).epsilon (0.03));

    const auto audio = readAudio (file);
    CHECK (audio.getMagnitude (0, audio.getNumSamples()) == doctest::Approx (0.5).epsilon (0.1));

    // The loudness report reads the MP3 back too.
    REQUIRE (exporter.files().size() == 1);
    CHECK (exporter.files()[0].integratedLufs.isDouble());
}

TEST_CASE ("a track panned to one side is 3 dB louder there, not twice as strong")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 1.0, 220.0, 0.25f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];
    Exporter exporter;
    Exporter::Settings s;
    s.bitDepth = 32;
    s.tailSeconds = 0.0;

    // Left and right, in decibels against the same track in the centre.
    const auto levels = [&] (float pan)
    {
        track->getVolumePlugin()->setPan (pan);
        const auto audio = readAudio (exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("panned.wav")));
        REQUIRE (audio.getNumChannels() == 2);
        const auto db = [&] (int channel) { return juce::Decibels::gainToDecibels (audio.getMagnitude (channel, 0, audio.getNumSamples()) / 0.25f); };
        return std::pair (db (0), db (1));
    };

    const auto [centreLeft, centreRight] = levels (0.0f);
    CHECK (centreLeft == doctest::Approx (0.0).epsilon (0.05));
    CHECK (centreRight == doctest::Approx (0.0).epsilon (0.05));

    for (const auto side : { -1.0f, 1.0f })
    {
        CAPTURE (side);
        const auto [left, right] = levels (side);
        MESSAGE ("panned " << side << ": left " << left << " dB, right " << right << " dB");
        CHECK (std::abs ((side < 0 ? left : right) - 3.01f) < 0.1f);
        CHECK ((side < 0 ? right : left) < -60.0f);
    }
}

TEST_CASE ("exporting in mono: one channel with both sides in it, whole song and sections")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 2.0, 220.0, 0.5f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    auto* track = te::getAudioTracks (song->getEdit())[0];
    Exporter exporter;
    Exporter::Settings s;
    s.bitDepth = 32;
    s.tailSeconds = 0.0;

    // Mono is the mean of what stereo has left and right: nothing louder, and neither side lost.
    for (const auto pan : { -1.0f, 0.0f, 1.0f })
    {
        CAPTURE (pan);
        track->getVolumePlugin()->setPan (pan);
        s.mono = false;
        const auto stereo = readAudio (exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("stereo.wav")));
        s.mono = true;
        const auto mono = readAudio (exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("mono.wav")));
        REQUIRE (stereo.getNumChannels() == 2);
        REQUIRE (mono.getNumChannels() == 1);
        REQUIRE (mono.getNumSamples() == stereo.getNumSamples());
        CHECK ((double) mono.getNumSamples() / s.sampleRate == doctest::Approx (2.0).epsilon (0.01)); // no tail

        float worst = 0;
        for (int i = 0; i < mono.getNumSamples(); ++i)
            worst = juce::jmax (worst, std::abs (mono.getSample (0, i) - 0.5f * (stereo.getSample (0, i) + stereo.getSample (1, i))));
        CHECK (worst < 0.001f);
        CHECK (mono.getMagnitude (0, mono.getNumSamples()) > 0.2f);
    }

    s.parts = { { "A", { 0.0, 1.0 } }, { "B", { 1.0, 2.0 } } };
    exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("parts"));
    REQUIRE (exporter.files().size() == 2);
    CHECK (readAudio (exporter.files()[1].file).getNumChannels() == 1);

    // Stems too, and two tracks of one name are two files.
    s.parts.clear();
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Low.wav"), 2.0, 110.0, 0.5f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    REQUIRE (te::getAudioTracks (song->getEdit()).size() == 2);
    for (auto* t : te::getAudioTracks (song->getEdit()))
        t->setName ("Same");
    s.stems = true;
    for (const auto mono : { false, true })
    {
        CAPTURE (mono);
        s.mono = mono;
        exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile (mono ? "mono stems" : "stems"));
        REQUIRE (exporter.files().size() == 2);
        CHECK (exporter.files()[0].file != exporter.files()[1].file);
        for (const auto& f : exporter.files())
        {
            REQUIRE (f.file.existsAsFile());
            const auto stem = readAudio (f.file);
            CHECK (stem.getNumChannels() == (mono ? 1 : 2));
            CHECK (stem.getMagnitude (0, stem.getNumSamples()) > 0.2f);
        }
    }
    s.stems = false;

    // To a loudness, by what the mono file measures.
    s.loudnessTarget = -20.0;
    exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("quiet.wav"));
    CHECK ((double) exporter.files()[0].integratedLufs == doctest::Approx (-20.0).epsilon (0.02));
    s.loudnessTarget.reset();

    if (Exporter::canWriteMp3())
    {
        s.format = "mp3";
        const auto mp3 = exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("mono.mp3"));
        CHECK (mp3.getSize() > 1000);
        CHECK (readAudio (mp3).getMagnitude (0, 48000) > 0.2f);
    }
}

TEST_CASE ("exporting a range writes exactly that part of the song")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 4.0, 220.0, 0.5f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);

    Exporter exporter;
    Exporter::Settings s;
    s.bitDepth = 32;
    s.range = juce::Range<double> (1.0, 2.5);
    const auto file = exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("range.wav"));

    double rate = 0;
    const auto audio = readAudio (file, &rate);
    CHECK ((double) audio.getNumSamples() / rate == doctest::Approx (1.5).epsilon (0.002));
    CHECK (audio.getMagnitude (0, audio.getNumSamples()) == doctest::Approx (0.5).epsilon (0.05));

    s.range = juce::Range<double> (1.0, 1.01);
    CHECK (Exporter::validate (s).isNotEmpty());
}

TEST_CASE ("exporting a range has what still sounds from before it, as in the song")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;

    // A tone that ends before the range, with a delay that goes on into it.
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 0.9, 220.0, 0.5f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    auto* tone = te::getAudioTracks (edit)[0];
    instruments::appendUserPlugin (*tone, effects::create (edit, "delay"));

    Exporter exporter;
    Exporter::Settings s;
    s.bitDepth = 32;
    double rate = 0;
    const auto whole = readAudio (exportAndWait (exporter, edit, s, temp.dir.getChildFile ("whole.wav")), &rate);
    s.range = juce::Range<double> (1.0, 2.0);

    for (const bool mono : { false, true })
    {
        CAPTURE (mono);
        s.mono = mono;
        const auto part = readAudio (exportAndWait (exporter, edit, s, temp.dir.getChildFile (mono ? "mono.wav" : "range.wav")));
        REQUIRE (part.getNumChannels() == (mono ? 1 : 2));
        REQUIRE (part.getNumSamples() == doctest::Approx (rate).epsilon (0.001));
        REQUIRE (part.getMagnitude (0, part.getNumSamples()) > 0.1f);

        float worst = 0;
        for (int i = 0; i < part.getNumSamples(); ++i)
        {
            const auto left = whole.getSample (0, i + (int) rate), right = whole.getSample (1, i + (int) rate);
            worst = juce::jmax (worst, std::abs (part.getSample (0, i) - (mono ? 0.5f * (left + right) : left)));
        }
        CHECK (worst < 0.001f);
    }

    // A note held over the range's start (0.5 to 1.75 s). By its level: the organ's waves start anywhere.
    tone->setMute (true);
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    instruments::setKind (*track, "instrument");
    instruments::appendUserPlugin (*track, instruments::create (edit, "organ"));
    auto clip = track->insertMIDIClip ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
    clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (2.5), 100, 0, nullptr);
    s.mono = false;
    const auto held = readAudio (exportAndWait (exporter, edit, s, temp.dir.getChildFile ("held.wav")));
    CHECK (held.getMagnitude (0, (int) (0.05 * rate)) > 0.02f);
}

TEST_CASE ("exports are measured, and can be normalised to a loudness under a peak ceiling")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    juce::StringArray errors;
    // A stereo 1 kHz tone 26 dB below full scale reads about -26 LUFS.
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Tone.wav"), 6.0, 1000.0, 0.05f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    Exporter exporter;
    Exporter::Settings s;
    s.endSeconds = 6.0;

    exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("plain.wav"));
    REQUIRE (exporter.files().size() == 1);
    const auto plain = exporter.files()[0];
    CHECK (plain.file == temp.dir.getChildFile ("plain.wav"));
    REQUIRE (plain.integratedLufs.isDouble());
    CHECK ((double) plain.integratedLufs == doctest::Approx (-26.0).epsilon (0.02));
    CHECK ((double) plain.truePeakDb == doctest::Approx (-26.0).epsilon (0.02));

    // To -14 LUFS: 12 dB up, the peak (-14 dBTP) stays under the -1 ceiling.
    s.loudnessTarget = -14.0;
    s.truePeakCeilingDb = -1.0;
    exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("streaming.wav"));
    REQUIRE (exporter.files().size() == 1);
    CHECK ((double) exporter.files()[0].integratedLufs == doctest::Approx (-14.0).epsilon (0.02));

    // To -5 LUFS under a -6 dBTP ceiling: the ceiling wins, the song lands quieter than asked.
    s.loudnessTarget = -5.0;
    s.truePeakCeilingDb = -6.0;
    exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("ceiling.wav"));
    REQUIRE (exporter.files().size() == 1);
    CHECK ((double) exporter.files()[0].truePeakDb <= -5.9);
    CHECK ((double) exporter.files()[0].integratedLufs == doctest::Approx (-6.0).epsilon (0.03));

    s.loudnessTarget = -60.0;
    CHECK (Exporter::validate (s).contains ("LUFS"));
}

TEST_CASE ("stems: a file per track and bus that makes sound, mutes left as they were")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Low.wav"), 1.0, 220.0, 0.5f),
                                  writeSine (temp.dir.getChildFile ("High.wav"), 1.0, 880.0, 0.25f),
                                  writeSine (temp.dir.getChildFile ("Muted.wav"), 1.0, 440.0, 0.5f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 3);
    auto tracks = te::getAudioTracks (edit);
    REQUIRE (tracks.size() == 3);
    auto* low = tracks[0];
    auto* high = tracks[1];
    auto* muted = tracks[2];
    muted->setMute (true);

    // An empty track, and a reverb bus fed only by the low tone.
    edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr)->setName ("Empty");
    auto bus = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    sends::makeBus (*bus, 0);
    bus->setName ("Echo Bus");
    instruments::appendUserPlugin (*bus, effects::create (edit, "delay"));
    REQUIRE (sends::addSend (*low, 0, 0.0f) != nullptr);
    REQUIRE (sends::addSend (*muted, 0, 0.0f) != nullptr); // muted: feeds the bus nothing

    const auto stems = Exporter::stemTracks (edit);
    REQUIRE (stems.size() == 3);
    CHECK (stems[0] == low);
    CHECK (stems[1] == high);
    CHECK (stems[2] == bus.get());

    Exporter exporter;
    Exporter::Settings s;
    s.stems = true;
    s.bitDepth = 32;
    s.endSeconds = 2.0;
    const auto folder = temp.dir.getChildFile ("Song Stems");
    exportAndWait (exporter, edit, s, folder);

    REQUIRE (exporter.files().size() == 3);
    CHECK (exporter.files()[0].name == low->getName());
    CHECK (exporter.files()[2].name == "Echo Bus");
    CHECK (exporter.files()[2].file == folder.getChildFile ("Echo Bus.wav"));
    CHECK (folder.findChildFiles (juce::File::findFiles, false).size() == 3);

    // The low stem is the dry tone only (its send goes to the bus stem): silent after the clip.
    const auto lowAudio = readAudio (exporter.files()[0].file);
    CHECK (lowAudio.getMagnitude (0, 24000) == doctest::Approx (0.5).epsilon (0.05));
    CHECK (lowAudio.getMagnitude (60000, 30000) < 0.001f);

    // The high stem has only the high tone (not the low one).
    const auto highAudio = readAudio (exporter.files()[1].file);
    CHECK (highAudio.getMagnitude (0, 24000) == doctest::Approx (0.25).epsilon (0.05));

    // The bus stem: the delay's echoes of the low tone, ringing on after the clip ends.
    const auto busAudio = readAudio (exporter.files()[2].file);
    CHECK (busAudio.getMagnitude (55000, 30000) > 0.01f);

    // Together the stems are the song: the mix is their sum (times the master volume, which
    // stems leave out), with nothing missing or counted twice.
    const auto files = exporter.files();
    Exporter::Settings whole;
    whole.bitDepth = 32;
    whole.endSeconds = 2.0;
    const auto mix = readAudio (exportAndWait (exporter, edit, whole, temp.dir.getChildFile ("mix.wav")));
    double cross = 0, sumSquares = 0, mixSquares = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < std::min (mix.getNumSamples(), lowAudio.getNumSamples()); ++i)
        {
            const double sum = (double) lowAudio.getSample (c, i) + highAudio.getSample (c, i) + busAudio.getSample (c, i);
            cross += sum * mix.getSample (c, i);
            sumSquares += sum * sum;
            mixSquares += (double) mix.getSample (c, i) * mix.getSample (c, i);
        }
    const auto gain = cross / sumSquares;
    const auto residual = mixSquares - gain * cross; // energy the stems don't explain
    CHECK (residual < mixSquares * 1e-4);
    CHECK (gain > 0.1);

    // Every stem was measured.
    for (const auto& f : files)
        CHECK (f.integratedLufs.isDouble());

    // Mutes are back as they were.
    CHECK_FALSE (low->isMuted (false));
    CHECK (muted->isMuted (false));
    CHECK_FALSE (exporter.isRenderingStems());
}

TEST_CASE ("sections: a file from each marker to the next, numbered; stems of the chosen tracks only")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Low.wav"), 3.0, 220.0, 0.5f),
                                  writeSine (temp.dir.getChildFile ("High.wav"), 1.0, 880.0, 0.25f) },
                                nullptr, tracktion::TimePosition(), errors).size() == 2);

    Exporter exporter;
    Exporter::Settings s;
    s.bitDepth = 32;
    CHECK (Exporter::sectionsOf (edit, s).empty()); // no markers

    // At 120: 1 s and 2 s. A clip starts before the first one.
    markers::setAll (edit, { { "a", 2.0, "Verse", {} }, { "b", 4.0, "Chorus: 1/2", {} } });
    s.parts = Exporter::sectionsOf (edit, s);
    REQUIRE (s.parts.size() == 3);
    CHECK (s.parts[0].name == "Start");
    CHECK (s.parts[1].range == juce::Range<double> (1.0, 2.0));
    CHECK (s.parts[2].range.getEnd() == doctest::Approx (6.0)); // the last clip's end and the usual tail

    // The end marker cuts the last one, and drops one that starts after it.
    auto ended = s;
    ended.endSeconds = 2.5;
    CHECK (Exporter::sectionsOf (edit, ended).back().range.getEnd() == doctest::Approx (2.5));
    ended.endSeconds = 1.5;
    CHECK (Exporter::sectionsOf (edit, ended).size() == 2);

    const auto folder = temp.dir.getChildFile ("Song Sections");
    exportAndWait (exporter, edit, s, folder);
    REQUIRE (exporter.files().size() == 3);
    CHECK (exporter.files()[1].file == folder.getChildFile ("02 Verse.wav"));
    CHECK (exporter.files()[2].file.getParentDirectory() == folder); // the slash in its name makes no folder

    double rate = 0;
    const auto verse = readAudio (exporter.files()[1].file, &rate);
    CHECK (verse.getNumSamples() == doctest::Approx (rate).epsilon (0.001));
    CHECK (verse.getMagnitude (0, 0, verse.getNumSamples()) > 0.3f); // the low tone goes on through it

    // Played one after the other they are the song: what rings over a cut goes on in the next file.
    auto* track = te::getAudioTracks (edit)[0];
    instruments::appendUserPlugin (*track, effects::create (edit, "delay"));
    Exporter::Settings whole;
    whole.bitDepth = 32;
    const auto mix = readAudio (exportAndWait (exporter, edit, whole, temp.dir.getChildFile ("mix.wav")));
    exportAndWait (exporter, edit, s, temp.dir.getChildFile ("Echoes"));
    REQUIRE (exporter.files().size() == 3);
    int at = 0;
    float worst = 0;
    for (const auto& f : exporter.files())
    {
        const auto part = readAudio (f.file);
        for (int i = 0; i < part.getNumSamples() && at < mix.getNumSamples(); ++i, ++at)
            worst = juce::jmax (worst, std::abs (part.getSample (0, i) - mix.getSample (0, at)));
    }
    CHECK (std::abs (at - mix.getNumSamples()) <= 1);
    CHECK (worst < 0.001f);

    // A loudness target sets each on its own; FLAC as asked.
    auto loud = s;
    loud.format = "flac";
    loud.bitDepth = 24;
    loud.loudnessTarget = -20.0;
    loud.parts = { { "One", { 0.0, 1.5 } }, { "Two", { 1.5, 3.0 } } };
    exportAndWait (exporter, edit, loud, temp.dir.getChildFile ("Loud"));
    REQUIRE (exporter.files().size() == 2);
    for (const auto& f : exporter.files())
    {
        CHECK (f.file.hasFileExtension ("flac"));
        CHECK ((double) f.integratedLufs == doctest::Approx (-20.0).epsilon (0.02));
    }

    // One of the two stems.
    Exporter::Settings one;
    one.stems = true;
    one.onlyTracks = { te::getAudioTracks (edit)[1]->itemID };
    exportAndWait (exporter, edit, one, temp.dir.getChildFile ("Stems"));
    REQUIRE (exporter.files().size() == 1);
    CHECK (exporter.files()[0].name == te::getAudioTracks (edit)[1]->getName());
}

TEST_CASE ("exported files carry the title, artist and album, FLAC too")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeSine (temp.dir.getChildFile ("Low.wav"), 2.0, 220.0, 0.5f) }, nullptr, tracktion::TimePosition(), errors).size() == 1);

    const auto album = juce::String::fromUTF8 ("\xe3\x81\x95\xe3\x81\x8f\xe3\x82\x89"); // さくら
    Exporter exporter;
    Exporter::Settings s;
    s.tags = { "Dawn", "The Band", album };

    s.format = "flac";
    const auto flac = exportAndWait (exporter, edit, s, temp.dir.getChildFile ("a.flac"));
    const auto tags = flactags::read (flac);
    CHECK (tags["TITLE"] == "Dawn");
    CHECK (tags["ARTIST"] == "The Band");
    CHECK (tags["ALBUM"] == album);

    // The sound is as without them.
    auto plain = s;
    plain.tags = {};
    plain.bitDepth = s.bitDepth = 24;
    const auto untagged = exportAndWait (exporter, edit, plain, temp.dir.getChildFile ("b.flac"));
    CHECK (flactags::read (untagged)["TITLE"].isEmpty());
    const auto withTags = readAudio (flac), without = readAudio (untagged);
    CHECK (withTags.getNumSamples() == without.getNumSamples());
    CHECK (withTags.getMagnitude (0, 0, 40000) == doctest::Approx (without.getMagnitude (0, 0, 40000)).epsilon (0.001));

    // Written again they replace, and a file that isn't FLAC is left alone.
    juce::StringPairArray other;
    other.set ("TITLE", "Dusk");
    CHECK (flactags::write (flac, other));
    CHECK (flactags::read (flac).size() == 1);
    CHECK (flactags::read (flac)["TITLE"] == "Dusk");
    CHECK (readAudio (flac).getNumSamples() == without.getNumSamples());
    const auto text = temp.dir.getChildFile ("not.flac");
    REQUIRE (text.replaceWithText ("hello"));
    CHECK_FALSE (flactags::write (text, other));
    CHECK (text.loadFileAsString() == "hello");

    // A FLAC whose block says it is longer than the file.
    juce::MemoryBlock cut ("fLaC\x84\xff\xff\xff....", 12);
    REQUIRE (text.replaceWithData (cut.getData(), cut.getSize()));
    CHECK_FALSE (flactags::write (text, other));

    const auto holds = [] (const juce::File& f, const char* what)
    {
        juce::MemoryBlock bytes;
        f.loadFileAsData (bytes);
        return std::string_view ((const char*) bytes.getData(), bytes.getSize()).find (what) != std::string_view::npos;
    };
    s.format = "wav";
    const auto wav = exportAndWait (exporter, edit, s, temp.dir.getChildFile ("c.wav"));
    CHECK (holds (wav, "INAM"));
    CHECK (holds (wav, "Dawn"));
    CHECK (holds (wav, "The Band"));
    s.format = "mp3";
    const auto mp3 = exportAndWait (exporter, edit, s, temp.dir.getChildFile ("d.mp3"));
    CHECK (holds (mp3, "TIT2"));
    CHECK (holds (mp3, "Dawn"));

    // Sections: the song's name and theirs, numbered.
    s.format = "flac";
    s.parts = { { "Verse", { 0.0, 1.0 } }, { "Chorus", { 1.0, 2.0 } } };
    exportAndWait (exporter, edit, s, temp.dir.getChildFile ("Sections"));
    REQUIRE (exporter.files().size() == 2);
    const auto second = flactags::read (exporter.files()[1].file);
    CHECK (second["TITLE"] == "Dawn - Chorus");
    CHECK (second["TRACKNUMBER"] == "2");
    CHECK (second["ARTIST"] == "The Band");
}

namespace
{
    /** A mono 32-bit float file of a tone at a rate of its own. */
    juce::File writeToneAt (const juce::File& file, double rate, double hz, double seconds)
    {
        juce::AudioBuffer<float> buffer (1, (int) std::lround (seconds * rate));
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));

        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (32));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()));
        return file;
    }

    /** How far the audio over [from, from + 1 s) is from that same tone, started at 0 s (dB, from its level). */
    double errorFromTone (const juce::AudioBuffer<float>& audio, double rate, double hz, double from)
    {
        double sum = 0;
        const auto first = (int) std::lround (from * rate), count = (int) rate;
        REQUIRE (audio.getNumSamples() >= first + count);
        for (int i = first; i < first + count; ++i)
            sum += juce::square (audio.getSample (0, i) - 0.5 * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
        return juce::Decibels::gainToDecibels (std::sqrt (2.0 * sum / count) / 0.5, -200.0);
    }
}

TEST_CASE ("a file at another sample rate than the export is as clean as one at the same")
{
    const auto exported = [] (double fileRate, double hz, double exportRate)
    {
        TempFolder temp;
        auto song = Project::createUntitled (engine());
        juce::StringArray errors;
        REQUIRE (song->importAudio ({ writeToneAt (temp.dir.getChildFile ("Tone.wav"), fileRate, hz, 3.0) },
                                    nullptr, tracktion::TimePosition(), errors).size() == 1);
        Exporter exporter;
        Exporter::Settings s;
        s.bitDepth = 32;
        s.sampleRate = exportRate;
        return readAudio (exportAndWait (exporter, song->getEdit(), s, temp.dir.getChildFile ("out.wav")));
    };

    // Up and down, from the start of the song: the same tone at the same moment, not a sample late.
    struct Case { double fileRate, hz, exportRate; };
    for (const auto& c : { Case { 44100, 1000, 48000 }, Case { 44100, 10000, 48000 }, Case { 44100, 18000, 48000 },
                           Case { 48000, 10000, 44100 }, Case { 96000, 10000, 48000 }, Case { 44100, 10000, 96000 } })
    {
        CAPTURE (c.fileRate);
        CAPTURE (c.hz);
        CAPTURE (c.exportRate);
        CHECK (errorFromTone (exported (c.fileRate, c.hz, c.exportRate), c.exportRate, c.hz, 1.0) < -80.0);
    }

    // What the export's rate can't hold is left out: it would come back as a lower tone (30 kHz as 18).
    const auto above = exported (96000, 30000, 48000);
    CHECK (juce::Decibels::gainToDecibels (above.getMagnitude (0, 48000, 48000)) < -80.0f);
}

TEST_CASE ("a file at another sample rate loops without a seam")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;
    // Half a second holds whole waves, so the loop goes on where it ends.
    REQUIRE (song->importAudio ({ writeToneAt (temp.dir.getChildFile ("Loop.wav"), 44100, 1000, 0.5) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (edit)[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    clip->setLoopRange ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (0.5) });
    clip->setEnd (tracktion::TimePosition::fromSeconds (3.0), true);

    Exporter exporter;
    Exporter::Settings s;
    s.bitDepth = 32;
    const auto audio = readAudio (exportAndWait (exporter, edit, s, temp.dir.getChildFile ("out.wav")));
    CHECK (errorFromTone (audio, 48000, 1000, 0.75) < -80.0);
}

TEST_CASE ("a clip played faster keeps a clean sound, at its higher pitch")
{
    TempFolder temp;
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    juce::StringArray errors;
    REQUIRE (song->importAudio ({ writeToneAt (temp.dir.getChildFile ("Tone.wav"), 48000, 4000, 4.0) },
                                nullptr, tracktion::TimePosition(), errors).size() == 1);
    auto* clip = dynamic_cast<te::WaveAudioClip*> (te::getAudioTracks (edit)[0]->getClips()[0]);
    REQUIRE (clip != nullptr);
    clip->setSpeedRatio (1.25);

    Exporter exporter;
    Exporter::Settings s;
    s.bitDepth = 32;
    const auto audio = readAudio (exportAndWait (exporter, edit, s, temp.dir.getChildFile ("out.wav")));
    CHECK (errorFromTone (audio, 48000, 5000, 1.0) < -80.0);
}
