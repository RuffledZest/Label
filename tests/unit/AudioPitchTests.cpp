// The pitch and notes of a recording (time and pitch step 6: docs/plan-time.md, daw/AudioPitch).
#include "TestHelpers.h"
#include "daw/AudioPitch.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 44100.0;
    constexpr double twoPi = juce::MathConstants<double>::twoPi;

    double hzOf (double midi) { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0); }

    struct Sung
    {
        double midi;   // the note (0: an unvoiced "s" instead)
        double seconds;
    };

    /** A synthetic singer: harmonics up to 5 kHz through two vowel formants, phase-continuous.
        Each note glides from the one before over `glide` seconds; `vibratoCents` either way at
        `vibratoHz`. A note of 0 is an "s": hissing noise, no pitch. */
    std::vector<float> sing (const std::vector<Sung>& line, double glide = 0.04, double vibratoCents = 0.0, double vibratoHz = 5.5, double sampleRate = rate)
    {
        std::vector<float> out;
        juce::Random random (17);
        double phase = 0.0, previous = 0.0, t = 0.0;

        for (size_t k = 0; k < line.size(); ++k)
        {
            const auto& note = line[k];
            // 10 ms fades where singing starts or stops (not between legato notes).
            const auto fadeIn = previous <= 0.0, fadeOut = k + 1 == line.size() || line[k + 1].midi <= 0.0;
            const auto count = (size_t) std::llround (note.seconds * sampleRate);
            for (size_t i = 0; i < count; ++i, t += 1.0 / sampleRate)
            {
                const auto inNote = (double) i / sampleRate;
                if (note.midi <= 0.0)
                {
                    // High-passed noise, like an "s".
                    out.push_back (0.15f * (random.nextFloat() - random.nextFloat()));
                    continue;
                }

                auto midi = note.midi;
                if (previous > 0.0 && inNote < glide)
                    midi = previous + (note.midi - previous) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * inNote / glide));
                midi += vibratoCents / 100.0 * std::sin (twoPi * vibratoHz * t);
                const auto f0 = hzOf (midi);
                phase += twoPi * f0 / sampleRate;

                double v = 0.0;
                for (int h = 1; h * f0 < 5000.0; ++h)
                {
                    const auto f = h * f0;
                    const auto formants = 1.0 / (1.0 + std::pow ((f - 700.0) / 250.0, 2.0)) + 0.5 / (1.0 + std::pow ((f - 1200.0) / 300.0, 2.0));
                    v += std::sin (h * phase) * (0.3 + formants) / h;
                }
                auto level = 0.2;
                if (fadeIn) level *= std::min (1.0, inNote / 0.01);
                if (fadeOut) level *= std::min (1.0, (note.seconds - inNote) / 0.01);
                out.push_back ((float) (level * v));
            }
            previous = note.midi;
        }
        return out;
    }

    std::vector<audiopitch::Note> notesIn (const std::vector<float>& s, double sampleRate = rate)
    {
        return audiopitch::notesOf (audiopitch::track (s.data(), (juce::int64) s.size(), sampleRate));
    }

    juce::String describe (const std::vector<audiopitch::Note>& notes)
    {
        juce::String text;
        for (const auto& n : notes)
            text << juce::String (n.start, 3) << "+" << juce::String (n.length, 3) << "@" << juce::String (n.pitch, 2) << " ";
        return text;
    }

    /** The notes found are the expected ones: pitch within `cents`, start and end within `seconds`. */
    void checkNotes (const std::vector<audiopitch::Note>& found, const std::vector<audiopitch::Note>& expected, double cents, double seconds)
    {
        INFO ("found: " << describe (found));
        REQUIRE (found.size() == expected.size());
        for (size_t i = 0; i < found.size(); ++i)
        {
            INFO ("note " << i);
            CHECK (std::abs (found[i].pitch - expected[i].pitch) * 100.0 <= cents);
            CHECK (std::abs (found[i].start - expected[i].start) <= seconds);
            CHECK (std::abs ((found[i].start + found[i].length) - (expected[i].start + expected[i].length)) <= seconds);
        }
    }
}

TEST_CASE ("audio pitch: a held note's pitch, low to high, without octave mistakes")
{
    for (double midi : { 40.0, 45.0, 57.0, 64.3, 72.0, 79.0, 80.95, 81.0, 84.0 }) // 82 Hz (a low E) to 1047 Hz (C6); A5 (81) was once missed
    {
        INFO ("midi " << midi);
        const auto s = sing ({ { midi, 1.0 } });
        const auto hz = audiopitch::track (s.data(), (juce::int64) s.size(), rate);
        REQUIRE (hz.size() == (size_t) (1.0 / audiopitch::framePeriod) + 1);

        // The middle of the note, frame by frame, within 5 cents.
        for (size_t i = 40; i < 160; ++i)
            CHECK (std::abs (audiopitch::midiOf (hz[i]) - midi) * 100.0 <= 5.0);

        checkNotes (notesIn (s), { { 0.0, 1.0, midi } }, 3.0, 0.02);
    }
}

TEST_CASE ("audio pitch: a melody sung legato is cut into its notes where the pitch steps")
{
    const std::vector<Sung> line { { 57, 0.4 }, { 59, 0.3 }, { 60, 0.3 }, { 64, 0.6 }, { 62, 0.5 } };
    std::vector<audiopitch::Note> expected;
    double at = 0.0;
    for (const auto& n : line)
    {
        expected.push_back ({ at, n.seconds, n.midi });
        at += n.seconds;
    }
    // A 40 ms glide between notes: the cut is where the pitch is halfway, 20 ms into the next.
    for (size_t i = 1; i < expected.size(); ++i)
    {
        expected[i - 1].length += 0.02;
        expected[i].start += 0.02;
        expected[i].length -= 0.02;
    }

    checkNotes (notesIn (sing (line)), expected, 5.0, 0.02);
}

TEST_CASE ("audio pitch: vibrato stays one note, centred where it swings around")
{
    // Half a semitone either way at 5.5 Hz, and a wide one (80 cents) at 6 Hz.
    checkNotes (notesIn (sing ({ { 62, 1.5 } }, 0.04, 50.0, 5.5)), { { 0.0, 1.5, 62.0 } }, 10.0, 0.03);
    checkNotes (notesIn (sing ({ { 62, 1.5 } }, 0.04, 80.0, 6.0)), { { 0.0, 1.5, 62.0 } }, 15.0, 0.03);

    // With vibrato, steps of a semitone are still found.
    const auto notes = notesIn (sing ({ { 60, 0.6 }, { 61, 0.6 }, { 63, 0.6 } }, 0.05, 40.0, 5.5));
    INFO ("found: " << describe (notes));
    REQUIRE (notes.size() == 3);
    CHECK (std::abs (notes[0].pitch - 60.0) * 100.0 <= 10.0);
    CHECK (std::abs (notes[1].pitch - 61.0) * 100.0 <= 10.0);
    CHECK (std::abs (notes[2].pitch - 63.0) * 100.0 <= 10.0);
}

TEST_CASE ("audio pitch: an unvoiced sound between notes splits them and has no pitch")
{
    const auto s = sing ({ { 64, 0.5 }, { 0, 0.15 }, { 64, 0.5 } });
    const auto hz = audiopitch::track (s.data(), (juce::int64) s.size(), rate);
    // In the "s" (0.53-0.62 s, away from its edges): no pitch.
    for (size_t i = 106; i < 124; ++i)
        CHECK (hz[i] == 0.0f);
    checkNotes (audiopitch::notesOf (hz), { { 0.0, 0.5, 64.0 }, { 0.65, 0.5, 64.0 } }, 5.0, 0.03);
}

TEST_CASE ("audio pitch: silence and noise have no notes; a short blip isn't one")
{
    CHECK (notesIn (std::vector<float> ((size_t) rate, 0.0f)).empty());
    CHECK (notesIn (sing ({ { 0, 1.0 } })).empty());
    // 40 ms of voice between two "s" sounds: shorter than a note.
    CHECK (notesIn (sing ({ { 0, 0.3 }, { 60, 0.04 }, { 0, 0.3 } })).empty());
}

TEST_CASE ("audio pitch: long recordings are tracked in parts that join seamlessly")
{
    // 25 s: three parts. A note held across the 10 s and 20 s joins stays one note.
    const auto s = sing ({ { 57, 9.0 }, { 60, 2.0 }, { 0, 0.5 }, { 55, 13.5 } });
    const auto hz = audiopitch::track (s.data(), (juce::int64) s.size(), rate);
    CHECK (hz.size() == (size_t) (25.0 / audiopitch::framePeriod) + 1);
    checkNotes (audiopitch::notesOf (hz), { { 0.0, 9.02, 57.0 }, { 9.02, 1.98, 60.0 }, { 11.5, 13.5, 55.0 } }, 5.0, 0.03);
}

TEST_CASE ("audio pitch: other sample rates; a file; a stop; an unreadable file")
{
    for (double sampleRate : { 22050.0, 48000.0, 96000.0 })
    {
        INFO ("rate " << sampleRate);
        const auto s = sing ({ { 60, 0.5 }, { 67, 0.5 } }, 0.04, 0.0, 5.5, sampleRate);
        checkNotes (notesIn (s, sampleRate), { { 0.0, 0.52, 60.0 }, { 0.52, 0.48, 67.0 } }, 5.0, 0.02);
    }

    TempFolder temp;
    const auto s = sing ({ { 69, 0.6 }, { 0, 0.2 }, { 72, 0.6 } }, 0.04, 0.0, 5.5, 48000.0);
    juce::AudioBuffer<float> b (2, (int) s.size());
    for (int ch = 0; ch < 2; ++ch)
        b.copyFrom (ch, 0, s.data(), (int) s.size());
    const auto file = temp.dir.getChildFile ("sung.wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    auto& formats = engine().getAudioFileFormatManager().readFormatManager;
    const auto result = audiopitch::listen (file, formats);
    CHECK (result.read);
    CHECK (result.hz.size() == (size_t) (1.4 / audiopitch::framePeriod) + 1);
    checkNotes (result.notes, { { 0.0, 0.6, 69.0 }, { 0.8, 0.6, 72.0 } }, 5.0, 0.03);

    const auto stopped = audiopitch::listen (file, formats, [] { return true; });
    CHECK_FALSE (stopped.read);
    CHECK (stopped.hz.empty());

    const auto junk = temp.dir.getChildFile ("junk.wav");
    junk.replaceWithText ("not audio");
    CHECK_FALSE (audiopitch::listen (junk, formats).read);
}


TEST_CASE ("audio pitch: a grace note shorter than a note joins the note nearer its pitch")
{
    // 40 ms of E flat between a C and an E: part of the E.
    checkNotes (notesIn (sing ({ { 60, 0.5 }, { 63, 0.04 }, { 64, 0.5 } }, 0.01)), { { 0.0, 0.5, 60.0 }, { 0.5, 0.54, 64.0 } }, 5.0, 0.03);
    // ...and of C sharp: part of the C.
    checkNotes (notesIn (sing ({ { 60, 0.5 }, { 61, 0.04 }, { 64, 0.5 } }, 0.01)), { { 0.0, 0.54, 60.0 }, { 0.54, 0.5, 64.0 } }, 5.0, 0.03);
}
