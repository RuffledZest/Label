#include "TestVoice.h"
#include "TestHelpers.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace label::test
{

namespace
{
    constexpr double rate = 44100.0;
    constexpr double pitchHz = 220.0;

    struct Formants { double f1, f2, f3; };

    Formants vowelFormants (char vowel)
    {
        switch (vowel)
        {
            case 'a': return { 800, 1200, 2500 };
            case 'i': return { 300, 2300, 3000 };
            case 'u': return { 350, 1300, 2400 };
            case 'e': return { 500, 1900, 2600 };
            case 'o': return { 500, 850, 2500 };
            default:  return { 250, 2000, 2800 }; // n: a nasal murmur
        }
    }

    double resonance (double f, double centre, double bandwidth)
    {
        const auto r = f / centre;
        return 1.0 / std::sqrt ((1.0 - r * r) * (1.0 - r * r) + (f * bandwidth / (centre * centre)) * (f * bandwidth / (centre * centre)));
    }

    /** A voiced sound: harmonics of a slightly wavering 220 Hz, shaped by formants. */
    void addVoiced (std::vector<float>& out, int from, int count, Formants formants, float level, double& phase)
    {
        const int harmonics = (int) (7500.0 / pitchHz);
        std::vector<double> amplitude ((size_t) harmonics + 1);

        for (int h = 1; h <= harmonics; ++h)
        {
            const auto f = h * pitchHz;
            amplitude[(size_t) h] = (1.0 / h) * resonance (f, formants.f1, 80) * resonance (f, formants.f2, 100) * 0.6
                                    * (0.4 + 0.6 * resonance (f, formants.f3, 140));
        }

        double norm = 0;
        for (auto a : amplitude) norm += a;

        for (int i = 0; i < count; ++i)
        {
            const auto t = (from + i) / rate;
            const auto hz = pitchHz * (1.0 + 0.004 * std::sin (juce::MathConstants<double>::twoPi * 4.0 * t));
            phase += juce::MathConstants<double>::twoPi * hz / rate;

            double v = 0;
            for (int h = 1; h <= harmonics; ++h)
                v += amplitude[(size_t) h] * std::sin (h * phase);

            out[(size_t) (from + i)] += level * (float) (v / norm);
        }
    }

    /** Filtered noise (a two-pole resonator) with a linear envelope from `start` to `end` level. */
    void addNoise (std::vector<float>& out, int from, int count, double centre, double q, float start, float end, juce::Random& random)
    {
        const auto w = juce::MathConstants<double>::twoPi * centre / rate;
        const auto r = std::exp (-w / (2.0 * q));
        const auto a1 = 2.0 * r * std::cos (w), a2 = -r * r;
        double y1 = 0, y2 = 0;

        for (int i = 0; i < count; ++i)
        {
            const auto x = random.nextFloat() * 2.0 - 1.0;
            const auto y = (1.0 - r) * x + a1 * y1 + a2 * y2;
            y2 = y1;
            y1 = y;
            const auto envelope = start + (end - start) * (float) i / (float) std::max (1, count - 1);
            out[(size_t) (from + i)] += envelope * (float) y * 2.5f;
        }
    }

    struct Sound
    {
        const char* kana;
        char consonant; // 0, 'k', 's', 't', 'n', 'm', 'r'
        char vowel;
    };

    constexpr Sound sounds[] {
        { "あ", 0, 'a' }, { "い", 0, 'i' }, { "う", 0, 'u' }, { "え", 0, 'e' }, { "お", 0, 'o' },
        { "か", 'k', 'a' }, { "き", 'k', 'i' }, { "く", 'k', 'u' }, { "け", 'k', 'e' }, { "こ", 'k', 'o' },
        { "さ", 's', 'a' }, { "し", 's', 'i' }, { "す", 's', 'u' }, { "せ", 's', 'e' }, { "そ", 's', 'o' },
        { "た", 't', 'a' }, { "て", 't', 'e' }, { "と", 't', 'o' },
        { "な", 'n', 'a' }, { "に", 'n', 'i' }, { "ぬ", 'n', 'u' }, { "ね", 'n', 'e' }, { "の", 'n', 'o' },
        { "ま", 'm', 'a' }, { "み", 'm', 'i' }, { "む", 'm', 'u' }, { "め", 'm', 'e' }, { "も", 'm', 'o' },
        { "ら", 'r', 'a' }, { "り", 'r', 'i' }, { "る", 'r', 'u' }, { "れ", 'r', 'e' }, { "ろ", 'r', 'o' },
        { "ん", 0, 'n' },
    };

    int consonantMs (char c)
    {
        switch (c)
        {
            case 'k': return 45;
            case 's': return 110;
            case 't': return 40;
            case 'n': case 'm': return 60;
            case 'r': return 20;
            default:  return 0;
        }
    }

    /** Hiragana -> Shift-JIS: the hiragana block maps in order onto 0x829F..0x82F1. */
    void appendShiftJis (juce::MemoryOutputStream& out, const juce::String& text)
    {
        for (auto p = text.getCharPointer(); ! p.isEmpty(); ++p)
        {
            const auto c = *p;

            if (c >= 0x3041 && c <= 0x3093)
            {
                const unsigned char bytes[] { 0x82, (unsigned char) (0x9F + (c - 0x3041)) };
                out.write (bytes, 2);
            }
            else
            {
                jassert (c < 0x80);
                out.writeByte ((char) c);
            }
        }
    }
}

juce::File makeTestVoicebank (const juce::File& folder)
{
    folder.createDirectory();
    juce::MemoryOutputStream oto;
    int index = 0;

    for (const auto& sound : sounds)
    {
        juce::Random random (1000 + index++);
        const auto lead = 80, release = 40, tail = 40, vowelMs = 500;
        const auto cMs = consonantMs (sound.consonant);
        const auto totalMs = lead + cMs + vowelMs + release + tail;
        std::vector<float> samples ((size_t) (totalMs * rate / 1000.0), 0.0f);
        const auto ms = [] (int m) { return (int) (m * rate / 1000.0); };
        double phase = 0;

        const auto c0 = ms (lead), v0 = ms (lead + cMs);

        switch (sound.consonant)
        {
            case 'k': addNoise (samples, c0 + ms (15), ms (18), 2500, 4, 0.35f, 0.1f, random);
                      addNoise (samples, c0 + ms (33), ms (12), 1800, 1.5, 0.08f, 0.05f, random); break;
            case 's': addNoise (samples, c0, ms (110), 6000, 1.2, 0.05f, 0.25f, random); break;
            case 't': addNoise (samples, c0 + ms (15), ms (12), 4000, 3, 0.4f, 0.1f, random);
                      addNoise (samples, c0 + ms (27), ms (13), 3000, 1.5, 0.08f, 0.04f, random); break;
            case 'n': addVoiced (samples, c0, ms (60), { 250, 2000, 2800 }, 0.25f, phase); break;
            case 'm': addVoiced (samples, c0, ms (60), { 250, 1100, 2500 }, 0.25f, phase); break;
            case 'r': addVoiced (samples, c0, ms (20), { 350, 1300, 2000 }, 0.3f, phase); break;
            default: break;
        }

        addVoiced (samples, v0, ms (vowelMs + release), vowelFormants (sound.vowel), sound.vowel == 'n' ? 0.3f : 0.5f, phase);

        // Fades: in over 10 ms at the vowel, out over the release.
        for (int i = 0; i < ms (10); ++i)
            samples[(size_t) (v0 + i)] *= (float) i / (float) ms (10);
        for (int i = 0; i < ms (release); ++i)
            samples[(size_t) (v0 + ms (vowelMs) + i)] *= 1.0f - (float) i / (float) ms (release);

        const auto name = juce::String::fromUTF8 (sound.kana);
        const auto file = folder.getChildFile (name + ".wav");
        file.deleteFile();

        juce::AudioBuffer<float> buffer (1, (int) samples.size());
        buffer.copyFrom (0, 0, samples.data(), (int) samples.size());

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (16));
        jassert (writer != nullptr);
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        writer.reset();

        // file.wav=alias,offset,consonant,cutoff,preutterance,overlap (ms). The vowel starts at
        // offset + preutterance, so it lands on the note's start.
        const auto offset = lead - 20;
        const auto pre = 20 + cMs;
        const auto line = name + ".wav=" + name + "," + juce::String (offset) + "," + juce::String (pre + 40) + ","
                        + juce::String (-(pre + vowelMs)) + "," + juce::String (pre) + ","
                        + juce::String (cMs > 0 ? std::min (20, cMs / 3) + 5 : 5) + "\r\n";
        appendShiftJis (oto, line);
    }

    folder.getChildFile ("oto.ini").replaceWithData (oto.getData(), oto.getDataSize());
    folder.getChildFile ("character.txt").replaceWithText ("name=Label Test Voice\r\nauthor=Label tests\r\n");
    return folder;
}

const juce::File& sharedTestVoicebank()
{
    static TempFolder folder;
    static const auto bank = makeTestVoicebank (folder.dir.getChildFile ("Label Test Voice"));
    return bank;
}

} // namespace label::test
