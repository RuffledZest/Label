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

//==============================================================================
namespace
{
    /** An ARPAbet phoneme of the English test voice: a vowel (formants) or a consonant. */
    struct Phone
    {
        const char* name;
        bool vowel;
        Formants formants;   // vowels and voiced consonants
        double noiseHz = 0;  // fricatives: the noise's centre
        int ms = 0;          // a consonant's length
    };

    const Phone phones[] {
        { "ih", true, { 400, 1900, 2550 } },
        { "ah", true, { 640, 1190, 2390 } },
        { "ao", true, { 570, 840, 2410 } },
        { "aw", true, { 720, 1150, 2400 } },
        { "s", false, {}, 6000, 110 },
        { "ng", false, { 250, 1000, 2400 }, 0, 70 },
        { "n", false, { 250, 2000, 2800 }, 0, 60 },
    };

    const Phone& phone (const juce::String& name)
    {
        for (const auto& p : phones)
            if (name == p.name)
                return p;

        jassertfalse;
        return phones[0];
    }

    /** Appends one phoneme to `samples` from `at`: a vowel over `vowelMs`, a consonant over its own length. */
    int addPhone (std::vector<float>& samples, int at, const Phone& p, int vowelMs, juce::Random& random, double& phase)
    {
        const auto count = (int) ((p.vowel ? vowelMs : p.ms) * rate / 1000.0);

        if (p.vowel)
            addVoiced (samples, at, count, p.formants, 0.5f, phase);
        else if (p.noiseHz > 0)
            addNoise (samples, at, count, p.noiseHz, 1.2, 0.15f, 0.2f, random);
        else
            addVoiced (samples, at, count, p.formants, 0.25f, phase);

        return at + count;
    }
}

juce::File makeTestEnglishVoicebank (const juce::File& folder)
{
    folder.createDirectory();
    juce::String oto;
    int index = 0;

    // Every join "sing a song now" sings, plus each vowel from and into silence.
    for (const char* alias : { "- s", "s ih", "ih ng", "ng ah", "ah s", "s ao", "ao ng", "ng n", "n aw", "aw -",
                               "ng -", "- n", "- ih", "- ah", "- ao", "- aw", "ih -", "ah -", "ao -" })
    {
        const auto parts = juce::StringArray::fromTokens (alias, " ", "");
        juce::Random random (2000 + index++);
        const auto lead = 80, tail = 60, vowelMs = 400;
        const auto ms = [] (int m) { return (int) (m * rate / 1000.0); };
        std::vector<float> samples ((size_t) ms (lead + 2 * vowelMs + tail + 200), 0.0f);
        double phase = 0;

        // [first part][second part]: "-" is silence (a short one before, a fade after).
        auto at = ms (lead);
        int point = at; // where the second part starts: the oto's preutterance

        if (parts[0] != "-")
            at = addPhone (samples, at, phone (parts[0]), 150, random, phase);

        point = at;

        if (parts[1] != "-")
            at = addPhone (samples, at, phone (parts[1]), vowelMs, random, phase);
        else
            at += ms (80); // the release into silence

        // A 5 ms fade at either end of what was written.
        for (int i = 0; i < ms (5); ++i)
        {
            samples[(size_t) (ms (lead) + i)] *= (float) i / (float) ms (5);
            samples[(size_t) (at - 1 - i)] *= (float) i / (float) ms (5);
        }

        samples.resize ((size_t) (at + ms (tail)));
        const auto file = folder.getChildFile ("en" + juce::String (index) + ".wav");
        file.deleteFile();

        juce::AudioBuffer<float> buffer (1, (int) samples.size());
        buffer.copyFrom (0, 0, samples.data(), (int) samples.size());
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (16));
        jassert (writer != nullptr);
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        writer.reset();

        // offset 20 ms before the sound, preutterance at the second part, the first part and a
        // little of the second unstretched, the rest of the second part stretched.
        const auto toMs = [] (int samplesCount) { return (int) std::lround (samplesCount * 1000.0 / rate); };
        const auto offset = lead - 20;
        const auto pre = toMs (point) - offset;
        const auto length = toMs (at) - offset;
        oto << file.getFileName() << "=" << alias << "," << offset << "," << (pre + 30) << "," << -length << ","
            << pre << "," << std::min (20, std::max (5, pre / 3)) << "\r\n";
    }

    folder.getChildFile ("oto.ini").replaceWithText (oto, false, false, "\r\n");
    folder.getChildFile ("character.txt").replaceWithText ("name=Label Test Voice EN\r\nauthor=Label tests\r\n");
    return folder;
}

const juce::File& sharedTestEnglishVoicebank()
{
    static TempFolder folder;
    static const auto bank = makeTestEnglishVoicebank (folder.dir.getChildFile ("Label Test Voice EN"));
    return bank;
}

} // namespace label::test
