// The modelled Japanese instruments: in tune at every rate, the same whatever the block size, the
// flute's breath a part of its own (none at 0), one breath over joined notes, and saved with a song.
#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "dsp/JapaneseInstruments.h"

using namespace label;
using namespace label::test;

namespace
{
    /** One note, held for `held` seconds, as `seconds` of sound. */
    std::vector<float> pluck (PluckedStrings::Settings s, int note, double rate = 48000.0, double seconds = 1.0, double held = 1.0, float velocity = 0.8f, int block = 256)
    {
        PluckedStrings strings;
        strings.prepare (rate);
        strings.noteOn (s, note, velocity);
        std::vector<float> out ((size_t) (seconds * rate), 0.0f);
        const auto end = (int) (held * rate);
        for (int i = 0; i < (int) out.size();)
        {
            if (i == end)
                strings.noteOff (note);
            const auto n = juce::jmin (block, (int) out.size() - i, i < end ? end - i : block);
            strings.render (s, out.data() + i, n);
            i += n;
        }
        return out;
    }

    std::vector<float> blow (Flute::Settings s, int note, double rate = 48000.0, double seconds = 1.0, int block = 256)
    {
        Flute flute;
        flute.prepare (rate);
        flute.noteOn (note, 0.8f);
        std::vector<float> out ((size_t) (seconds * rate), 0.0f);
        for (int i = 0; i < (int) out.size(); i += block)
            flute.render (s, out.data() + i, juce::jmin (block, (int) out.size() - i));
        return out;
    }

    /** How strong one frequency is between two times (a Hann window, so its neighbours don't leak in). */
    double strengthAt (const std::vector<float>& x, double hz, double rate, double from, double to)
    {
        const auto a = (size_t) (from * rate), n = (size_t) ((to - from) * rate);
        double re = 0, im = 0;
        for (size_t i = 0; i < n; ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / (double) n);
            const auto p = juce::MathConstants<double>::twoPi * hz * (double) i / rate;
            re += w * x[a + i] * std::cos (p);
            im += w * x[a + i] * std::sin (p);
        }
        return 4.0 * std::sqrt (re * re + im * im) / (double) n;
    }

    /** How far from its note it sounds, in cents. */
    double centsOff (const std::vector<float>& x, double hz, double rate, double from, double to)
    {
        double best = 0, at = 0;
        for (double cents = -40; cents <= 40; cents += 0.5)
            if (const auto s = strengthAt (x, hz * std::exp2 (cents / 1200.0), rate, from, to); s > best)
            {
                best = s;
                at = cents;
            }
        return at;
    }

    double levelDb (const std::vector<float>& x, double rate, double from, double to)
    {
        double sum = 0;
        for (auto i = (size_t) (from * rate); i < (size_t) (to * rate); ++i)
            sum += (double) x[i] * x[i];
        return 10.0 * std::log10 (sum / ((to - from) * rate) + 1.0e-20);
    }

    float peakOf (const std::vector<float>& x)
    {
        float peak = 0;
        for (const auto v : x)
        {
            REQUIRE (std::isfinite (v));
            peak = juce::jmax (peak, std::abs (v));
        }
        return peak;
    }
}

TEST_CASE ("plucked strings: in tune at every sample rate, and as loud over the keyboard")
{
    for (int instrument = 0; instrument < PluckedStrings::numInstruments; ++instrument)
        for (const auto rate : { 44100.0, 48000.0, 96000.0 })
            for (const auto note : { 45, 57, 69, 81 })
            {
                CAPTURE (instrument);
                CAPTURE (rate);
                CAPTURE (note);
                const auto x = pluck ({ instrument, 0.5, 0.5, 0.0 }, note, rate);
                CHECK (std::abs (centsOff (x, model::hzOf (note), rate, 0.1, 0.6)) < 4.0);
                CHECK (peakOf (x) > 0.4f);
                CHECK (peakOf (x) < 1.5f);
            }
}

TEST_CASE ("plucked strings: ring, buzz, bend, release and the pedal do what they say")
{
    const double rate = 48000.0;
    const auto level = [&] (const std::vector<float>& x, double at) { return levelDb (x, rate, at, at + 0.1); };

    const auto normal = pluck ({ PluckedStrings::koto, 0, 0.5, 0 }, 69, rate, 1.5, 1.5);
    CHECK (level (pluck ({ PluckedStrings::koto, 0, 1.0, 0 }, 69, rate, 1.5, 1.5), 1.2) > level (normal, 1.2) + 10.0);
    CHECK (level (pluck ({ PluckedStrings::koto, 0, 0.0, 0 }, 69, rate, 1.5, 1.5), 0.5) < level (normal, 0.5) - 10.0);
    CHECK (level (normal, 1.2) < level (normal, 0.1) - 10.0); // it dies away by itself

    CHECK (pluck ({ PluckedStrings::biwa, 1.0, 0.5, 0 }, 52) != pluck ({ PluckedStrings::biwa, 0.0, 0.5, 0 }, 52));
    CHECK (std::abs (centsOff (pluck ({ PluckedStrings::koto, 0, 0.5, 2.0 }, 69), model::hzOf (71), rate, 0.1, 0.6)) < 4.0);

    // A shamisen's string is stopped by the finger leaving it; a pedal holds it.
    CHECK (level (pluck ({ PluckedStrings::shamisen, 0.5, 0.5, 0 }, 57, rate, 1.0, 0.2), 0.7) < level (pluck ({ PluckedStrings::shamisen, 0.5, 0.5, 0 }, 57, rate, 1.0, 1.0), 0.7) - 10.0);
    PluckedStrings strings;
    strings.prepare (rate);
    const PluckedStrings::Settings s { PluckedStrings::koto, 0, 0.0, 0 };
    std::vector<float> out (48000, 0.0f);
    strings.noteOn (s, 60, 0.8f);
    strings.setPedal (true);
    strings.noteOff (60);
    strings.render (s, out.data(), 24000);
    CHECK (strings.numSounding() == 1);
    strings.fadeAll();
    strings.render (s, out.data(), 24000);
    CHECK (strings.numSounding() == 0);
}

TEST_CASE ("plucked strings: more notes than there are strings, the lowest and the highest, stay finite and end")
{
    for (const auto rate : { 22050.0, 48000.0, 192000.0 })
    {
        PluckedStrings strings;
        strings.prepare (rate);
        std::vector<float> out ((size_t) (0.02 * rate), 0.0f);
        const PluckedStrings::Settings s { PluckedStrings::biwa, 1.0, 0.0, -2.0 };
        for (int note = 0; note < 128; ++note)
        {
            strings.noteOn (s, note, 1.0f);
            strings.render (s, out.data(), (int) out.size());
            strings.noteOff (note);
            CHECK (strings.numSounding() <= PluckedStrings::mostVoices);
        }
        CHECK (peakOf (out) < 100.0f);
        std::vector<float> after ((size_t) (4.0 * rate), 0.0f);
        strings.render (s, after.data(), (int) after.size());
        CHECK (strings.numSounding() == 0);
    }
}

TEST_CASE ("flutes: in tune at every sample rate, and as loud over their range")
{
    for (int instrument = 0; instrument < Flute::numInstruments; ++instrument)
        for (const auto rate : { 44100.0, 48000.0, 96000.0 })
            for (const auto note : { 57, 69, 81, 93 })
            {
                CAPTURE (instrument);
                CAPTURE (rate);
                CAPTURE (note);
                const auto x = blow ({ instrument, 0.5, 0.0 }, note, rate);
                CHECK (std::abs (centsOff (x, model::hzOf (note), rate, 0.3, 0.9)) < 6.0);
                CHECK (peakOf (x) > 0.4f);
                CHECK (peakOf (x) < 1.5f);
            }
}

TEST_CASE ("flutes: at Breath 0 there is only the tone, and turned up the air comes back")
{
    const double rate = 48000.0;
    for (int instrument = 0; instrument < Flute::numInstruments; ++instrument)
    {
        CAPTURE (instrument);
        // Above the tone's last overtone (2640 Hz) there is nothing but breath.
        const auto above = [&] (double breath)
        {
            const auto x = blow ({ instrument, breath, 0.0 }, 69, rate, 2.0);
            double sum = 0;
            for (double hz = 6000; hz <= 7000; hz += 25)
                sum += juce::square (strengthAt (x, hz, rate, 0.5, 1.9));
            return 10.0 * std::log10 (sum + 1.0e-20);
        };
        const auto none = above (0.0), normal = above (0.5), most = above (1.0);
        MESSAGE ("breath above the overtones: " << none << ", " << normal << ", " << most << " dB");
        CHECK (none < normal - 20.0);
        CHECK (most > normal + 9.0);

        // The tone itself is the same one.
        const auto tone = [&] (double breath) { return strengthAt (blow ({ instrument, breath, 0.0 }, 69, rate, 2.0), 440.0, rate, 0.5, 1.9); };
        CHECK (tone (0.0) == doctest::Approx (tone (0.5)).epsilon (0.05));

        // Nor is there a puff as a note starts.
        const auto start = [&] (double breath) { const auto x = blow ({ instrument, breath, 0.0 }, 69, rate, 0.2); double s = 0; for (double hz = 3000; hz < 6000; hz += 37) s += strengthAt (x, hz, rate, 0.0, 0.1); return s; };
        CHECK (start (0.5) > 2.0 * start (0.0));
    }
}

TEST_CASE ("flutes: notes that touch are one breath, a rest ends it, and a held note comes back")
{
    const double rate = 48000.0;
    const Flute::Settings s { Flute::shakuhachi, 0.0, 0.0 };
    Flute flute;
    flute.prepare (rate);
    std::vector<float> x;
    const auto play = [&] (double seconds)
    {
        std::vector<float> part ((size_t) (seconds * rate), 0.0f);
        flute.render (s, part.data(), (int) part.size());
        x.insert (x.end(), part.begin(), part.end());
    };

    flute.noteOn (69, 0.8f);
    play (0.5);
    flute.noteOff (69);
    flute.noteOn (72, 0.8f);    // as two notes side by side in a clip
    play (0.5);
    CHECK (levelDb (x, rate, 0.49, 0.53) > levelDb (x, rate, 0.3, 0.45) - 3.0); // no gap
    CHECK (std::abs (centsOff (x, model::hzOf (72), rate, 0.6, 1.0)) < 6.0);

    flute.noteOn (76, 0.8f);    // over the held 72
    play (0.3);
    flute.noteOff (76);
    play (0.5);
    CHECK (std::abs (centsOff (x, model::hzOf (72), rate, 1.4, 1.8)) < 6.0);

    flute.noteOff (72);
    play (1.0);
    CHECK_FALSE (flute.isSounding());
    CHECK (levelDb (x, rate, 2.5, 2.8) < -100.0);
}

TEST_CASE ("modelled instruments: the block size changes nothing")
{
    CHECK (pluck ({ PluckedStrings::shamisen, 0.5, 0.5, 0 }, 64, 48000.0, 0.5, 0.25, 0.8f, 64) == pluck ({ PluckedStrings::shamisen, 0.5, 0.5, 0 }, 64, 48000.0, 0.5, 0.25, 0.8f, 1000));
    CHECK (blow ({ Flute::shinobue, 0.7, 0.5 }, 76, 48000.0, 0.5, 64) == blow ({ Flute::shinobue, 0.7, 0.5 }, 76, 48000.0, 0.5, 1000));
}

TEST_CASE ("modelled instruments: saved with the song, knobs and all, and one from a later Label is kept")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    for (const auto* id : { "shinobue", "biwa", "koto" })
    {
        auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        REQUIRE (track != nullptr);
        instruments::setKind (*track, "instrument");
        instruments::appendUserPlugin (*track, instruments::create (edit, id));
    }
    const auto on = [] (Project& p, int i) { return instruments::userPlugins (*te::getAudioTracks (p.getEdit())[i])[0]; };
    dynamic_cast<FluteInstrument*> (on (*song, 0))->breath->setParameter (0.0f, juce::sendNotificationSync);
    dynamic_cast<PluckedInstrument*> (on (*song, 1))->setInstrument ("from a later Label", nullptr);
    CHECK (on (*song, 1)->getName() == "Koto"); // the first of them, until that Label opens it

    const auto json = song->toJson();
    juce::String error;
    juce::StringArray warnings;
    auto again = Project::open (engine(), song->getBundle(), error, warnings, &json);
    REQUIRE (again != nullptr);
    CHECK (warnings.isEmpty());
    auto* flute = dynamic_cast<FluteInstrument*> (on (*again, 0));
    REQUIRE (flute != nullptr);
    CHECK (flute->getName() == "Shinobue");
    CHECK (flute->breath->getCurrentValue() == doctest::Approx (0.0f));
    CHECK (on (*again, 1)->state[ModelledInstrument::instrumentProperty].toString() == "from a later Label");
    CHECK (dynamic_cast<PluckedInstrument*> (on (*again, 2))->buzz->getCurrentValue() == doctest::Approx (0.0f));
    CHECK (juce::JSON::toString (again->toJson()) == juce::JSON::toString (json));
}
