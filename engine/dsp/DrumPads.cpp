#include "dsp/DrumPads.h"
#include "dsp/DrumSounds.h"

#include <cmath>

namespace label::drums
{

namespace
{
    float numberIn (const juce::var& v, float fallback, float lowest, float highest)
    {
        const auto x = v.isDouble() || v.isInt() || v.isInt64() ? (double) v : (double) fallback;
        return std::isfinite (x) ? juce::jlimit (lowest, highest, (float) x) : fallback;
    }
}

bool PadSettings::operator== (const PadSettings& o) const
{
    return note == o.note && name == o.name && file == o.file && start == o.start && end == o.end && gainDb == o.gainDb && pan == o.pan && tune == o.tune
           && decay == o.decay && choke == o.choke && held == o.held;
}

PadSettings standardPad (int note)
{
    PadSettings pad;
    pad.note = note;

    for (const auto& s : sounds())
        if (s.note == note)
        {
            pad.name = s.name;
            pad.choke = s.choke;
        }

    return pad;
}

Pads padsFrom (const juce::String& property)
{
    Pads pads;
    for (int i = 0; i < numPads; ++i)
        pads[(size_t) i] = standardPad (firstNote + i);

    if (property.isEmpty())
        return pads;

    const auto parsed = juce::JSON::parse (property); // the list belongs to it
    if (const auto* list = parsed.getArray())
        for (const auto& p : *list)
        {
            const auto index = (int) p["note"] - firstNote;
            if (! juce::isPositiveAndBelow (index, numPads))
                continue;

            auto& pad = pads[(size_t) index];
            if (p["name"].isString())
                pad.name = p["name"].toString();
            if (p["file"].isString())
                pad.file = p["file"].toString();
            const auto seconds = [&p] (const char* key)
            {
                const auto& v = p[key];
                const auto x = v.isDouble() || v.isInt() || v.isInt64() ? (double) v : 0.0;
                return std::isfinite (x) && x > 0 ? x : 0.0;
            };
            pad.start = seconds ("start");
            pad.end = seconds ("end");
            if (pad.end > 0 && pad.end <= pad.start)
                pad.start = pad.end = 0;
            pad.gainDb = numberIn (p["gain"], pad.gainDb, -48.0f, 12.0f);
            pad.pan = numberIn (p["pan"], pad.pan, -1.0f, 1.0f);
            pad.tune = numberIn (p["tune"], pad.tune, -24.0f, 24.0f);
            pad.decay = numberIn (p["decay"], pad.decay, 0.0f, 10.0f);
            pad.choke = (int) numberIn (p["choke"], (float) pad.choke, 0.0f, 8.0f);
            if (p["held"].isBool())
                pad.held = (bool) p["held"];
        }

    return pads;
}

juce::String toProperty (const Pads& pads)
{
    juce::Array<juce::var> list;

    for (const auto& pad : pads)
    {
        const auto standard = standardPad (pad.note);
        if (pad == standard)
            continue;

        auto* o = new juce::DynamicObject();
        const juce::var item (o);
        const auto number = [o] (const char* key, float value, float usual)
        {
            // As written with three decimals: a float's own digits would be noise in the song's file.
            if (value != usual)
                o->setProperty (key, std::round ((double) value * 1000.0) / 1000.0);
        };

        o->setProperty ("note", pad.note);
        if (pad.name != standard.name)
            o->setProperty ("name", pad.name);
        if (pad.file.isNotEmpty())
            o->setProperty ("file", pad.file);
        if (pad.start > 0)
            o->setProperty ("start", pad.start);
        if (pad.end > 0)
            o->setProperty ("end", pad.end);
        number ("gain", pad.gainDb, standard.gainDb);
        number ("pan", pad.pan, standard.pan);
        number ("tune", pad.tune, standard.tune);
        number ("decay", pad.decay, standard.decay);
        if (pad.choke != standard.choke)
            o->setProperty ("choke", pad.choke);
        if (pad.held)
            o->setProperty ("held", true);
        list.add (item);
    }

    return list.isEmpty() ? juce::String() : juce::JSON::toString (juce::var (list), true);
}

juce::File fileOf (const PadSettings& pad, const juce::File& bundle)
{
    if (pad.file.isEmpty())
        return {};

    return juce::File::isAbsolutePath (pad.file) ? juce::File (pad.file) : bundle.getChildFile (pad.file);
}

juce::String soundKey (const PadSettings& pad)
{
    return pad.start > 0 || pad.end > 0 ? pad.file + "|" + juce::String (pad.start, 6) + "|" + juce::String (pad.end, 6) : pad.file;
}

std::shared_ptr<const Sample> readSample (juce::AudioFormatManager& formats, const juce::File& file, double rate, double start, double end)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0 || ! (reader->sampleRate > 0))
        return nullptr;

    const auto frames = [&] (double seconds) { return (juce::int64) std::llround (seconds * reader->sampleRate); };
    const auto cutFade = (int) frames (0.002);
    const auto first = juce::jlimit ((juce::int64) 0, reader->lengthInSamples, frames (start));
    const auto last = end > 0 ? juce::jlimit (first, reader->lengthInSamples, frames (end) + cutFade) : reader->lengthInSamples;
    if (last <= first)
        return nullptr;

    const auto most = frames (longestSeconds);
    const auto length = (int) juce::jmin (last - first, most);
    juce::AudioBuffer<float> audio (2, length);
    audio.clear();
    reader->read (&audio, 0, length, first, true, true); // a mono file fills both sides

    if (first > 0)
        audio.applyGainRamp (0, juce::jmin (length, cutFade), 0.0f, 1.0f);

    if (last - first > most)
    {
        const auto fade = juce::jmin (length, (int) (0.02 * reader->sampleRate));
        audio.applyGainRamp (length - fade, fade, 1.0f, 0.0f);
    }
    else if (last < reader->lengthInSamples)
    {
        const auto fade = juce::jmin (length, cutFade);
        audio.applyGainRamp (length - fade, fade, 1.0f, 0.0f);
    }

    auto sample = std::make_shared<Sample>();
    sample->left.assign (audio.getReadPointer (0), audio.getReadPointer (0) + length);
    sample->right.assign (audio.getReadPointer (1), audio.getReadPointer (1) + length);
    return atRate (sample, reader->sampleRate, rate);
}

std::shared_ptr<const Sample> atRate (std::shared_ptr<const Sample> from, double fromRate, double rate)
{
    if (from == nullptr || std::abs (fromRate - rate) < 0.01)
        return from;

    // A windowed sinc (Blackman), its cutoff at the lower rate's top, so a lower rate gets no
    // false tones. Its weights come from a table, read between entries.
    constexpr int lobes = 24, steps = 256;
    static const auto table = []
    {
        std::vector<double> t ((size_t) (lobes * steps + 2));
        for (size_t i = 0; i < t.size(); ++i)
        {
            const auto x = (double) i / steps, px = juce::MathConstants<double>::pi * x, w = px / lobes;
            t[i] = x >= lobes ? 0.0 : (i == 0 ? 1.0 : std::sin (px) / px) * (0.42 + 0.5 * std::cos (w) + 0.08 * std::cos (2.0 * w));
        }
        return t;
    }();

    const auto ratio = fromRate / rate;
    const auto cutoff = juce::jmin (1.0, 1.0 / ratio) * 0.97;
    const auto reach = lobes / cutoff;
    const auto length = from->length(), out = (int) std::ceil (length / ratio);

    auto to = std::make_shared<Sample>();
    to->left.resize ((size_t) out);
    to->right.resize ((size_t) out);

    for (int i = 0; i < out; ++i)
    {
        const auto centre = i * ratio;
        const auto first = juce::jmax (0, (int) std::ceil (centre - reach)), last = juce::jmin (length - 1, (int) std::floor (centre + reach));
        double l = 0, r = 0;

        for (int n = first; n <= last; ++n)
        {
            const auto at = std::abs (n - centre) * cutoff * steps;
            const auto index = juce::jmin ((size_t) at, table.size() - 2);
            const auto weight = table[index] + (table[index + 1] - table[index]) * (at - (double) index);
            l += weight * from->left[(size_t) n];
            r += weight * from->right[(size_t) n];
        }

        to->left[(size_t) i] = (float) (l * cutoff);
        to->right[(size_t) i] = (float) (r * cutoff);
    }

    return to;
}

} // namespace label::drums
