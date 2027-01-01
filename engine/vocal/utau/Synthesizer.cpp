#include "vocal/utau/Synthesizer.h"
#include "vocal/core/SincResampler.h"
#include <juce_audio_formats/juce_audio_formats.h>

#include <world/cheaptrick.h>
#include <world/d4c.h>
#include <world/harvest.h>
#include <world/synthesis.h>

namespace label::vocal
{

namespace
{
    constexpr double frameSeconds = framePeriodMs / 1000.0;
    constexpr double marginMs = 30.0;          // extra audio read around a sound, so analysis has context
    constexpr double releaseSeconds = 0.06;    // fade after a phrase's last note
    constexpr double silentLogPower = -36.0;   // ln of a power spectrum value that is effectively silence

    double midiToHz (double note)               { return 440.0 * std::pow (2.0, (note - 69.0) / 12.0); }
    double smoothstep (double x)                { x = juce::jlimit (0.0, 1.0, x); return x * x * (3.0 - 2.0 * x); }

    /** Reads [startMs, endMs) of a file as mono at voiceSampleRate. */
    std::vector<double> readMono (const juce::File& file, double startMs, double endMs, double* fileLengthMs)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr || reader->sampleRate <= 0)
            return {};

        const auto rate = reader->sampleRate;
        *fileLengthMs = (double) reader->lengthInSamples / rate * 1000.0;

        const auto first = juce::jlimit<juce::int64> (0, reader->lengthInSamples, (juce::int64) std::floor (startMs / 1000.0 * rate));
        const auto last = juce::jlimit<juce::int64> (first, reader->lengthInSamples, (juce::int64) std::ceil (endMs / 1000.0 * rate));
        const auto count = (int) (last - first);

        if (count <= 0)
            return {};

        juce::AudioBuffer<float> buffer ((int) reader->numChannels, count);
        reader->read (&buffer, 0, count, first, true, true);

        std::vector<float> mono ((size_t) count, 0.0f);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            juce::FloatVectorOperations::addWithMultiply (mono.data(), buffer.getReadPointer (ch), 1.0f / (float) buffer.getNumChannels(), count);

        if (std::abs (rate - voiceSampleRate) > 0.5)
        {
            // Resample to the render rate (a few banks are recorded at 48 or 96 kHz).
            mono = SincResampler::convert (mono.data(), count, rate, voiceSampleRate);
        }

        return { mono.begin(), mono.end() };
    }

    /** How periodic the recording is around `seconds` at the pitch `hz`: the normalised
        autocorrelation one period apart over about three periods (1 = repeats exactly,
        0 = noise). The best of a few lags near the period, in case the pitch is a little off. */
    double periodicity (const std::vector<double>& x, int fs, double seconds, double hz)
    {
        if (hz <= 0)
            return 0;

        const auto period = fs / hz;
        const auto window = (int) std::ceil (1.5 * period);
        const auto centre = (int) std::lround (seconds * fs);
        double best = 0;

        for (auto lag = (int) std::floor (0.97 * period); lag <= (int) std::ceil (1.03 * period); ++lag)
        {
            const auto first = centre - window - lag / 2;
            const auto last = centre + window - lag / 2;

            if (first < 0 || last + lag > (int) x.size())
                continue;

            double both = 0, a = 0, b = 0;
            for (auto n = first; n < last; ++n)
            {
                both += x[(size_t) n] * x[(size_t) (n + lag)];
                a += x[(size_t) n] * x[(size_t) n];
                b += x[(size_t) (n + lag)] * x[(size_t) (n + lag)];
            }

            if (a > 0 && b > 0)
                best = std::max (best, both / std::sqrt (a * b));
        }

        return best;
    }

    /** Harvest sometimes calls a quiet, breathy vowel unvoiced for long stretches: Milk English's
        "p ah" (A3) was voiced for its first 130 ms only, and the other 450 ms of a clearly periodic
        vowel were sung as noise ("of" in Auld Lang Syne broke up, 10 Dec 2026). So a frame left
        unvoiced next to a voiced one keeps a pitch near its neighbour's if the recording is clearly
        periodic there; it spreads frame by frame, forwards and backwards. An "s", "t" or "k" is
        never periodic enough, so consonants stay unvoiced. */
    void repairVoicing (const std::vector<double>& x, int fs, const std::vector<double>& times, std::vector<double>& f0)
    {
        constexpr double minPeriodicity = 0.6;

        // Of the pitches about as periodic as the best, the one nearest the neighbour's: periodicity
        // is nearly flat around the true pitch, and taking the exact peak made the line jitter
        // (220-238 Hz frame to frame), which the recording's own wobble then passed on.
        const auto pitchNear = [&] (size_t frame, double near)
        {
            double tried[13] {};
            double best = 0;

            for (int step = -6; step <= 6; ++step)
                best = std::max (best, tried[step + 6] = periodicity (x, fs, times[frame], near * (1.0 + 0.01 * step)));

            if (best < minPeriodicity)
                return 0.0;

            for (int away = 0; away <= 6; ++away)
                for (const auto step : { -away, away })
                    if (tried[step + 6] >= best - 0.02)
                        return near * (1.0 + 0.01 * step);

            return near;
        };

        for (size_t i = 1; i < f0.size(); ++i)
            if (f0[i] <= 0 && f0[i - 1] > 0)
                f0[i] = pitchNear (i, f0[i - 1]);

        for (size_t i = f0.size() - 1; i-- > 0;)
            if (f0[i] <= 0 && f0[i + 1] > 0)
                f0[i] = pitchNear (i, f0[i + 1]);
    }

    /** Where a sound's opening vowel ends, in ms from its start, looking no further than its
        preutterance; 0 if the spectrum never moves away from the opening vowel.

        A VCV sound ("a ら") opens on the vowel it is joined from. That vowel's spectrum stays
        put; the consonant changes it by several dB on average. So: compare each frame's
        spectral envelope (150 Hz-5 kHz) with the first 20 ms, and take the first point where
        it has moved more than 4.5 dB for 15 ms, minus 10 ms for the start of the change.
        On Teto's VCV bank that lands 120-180 ms in; the oto's overlap (where a borrowed sound
        started before) is 105-135 ms, which left the "a" audible: "blind" sang "ba-rind". */
    double leadInEnd (const SoundAnalysis& s, double preutteranceMs)
    {
        const auto hzPerBin = voiceSampleRate / s.fftSize;
        const auto low = (int) std::ceil (150.0 / hzPerBin), high = std::min (s.bins, (int) (5000.0 / hzPerBin));
        const auto last = std::min (s.frames, (int) (preutteranceMs / framePeriodMs));
        constexpr int referenceFrames = 4, holdFrames = 3;
        constexpr double dbPerLn = 4.342944819; // 10 / ln (10)

        if (last <= referenceFrames + holdFrames || high <= low)
            return 0;

        std::vector<double> reference ((size_t) (high - low), 0.0);
        for (int i = 1; i <= referenceFrames; ++i)
            for (int b = low; b < high; ++b)
                reference[(size_t) (b - low)] += s.logSpectrum[(size_t) i * (size_t) s.bins + (size_t) b] / referenceFrames;

        int run = 0;

        for (int i = referenceFrames + 1; i < last; ++i)
        {
            double distance = 0;
            for (int b = low; b < high; ++b)
                distance += std::abs (s.logSpectrum[(size_t) i * (size_t) s.bins + (size_t) b] - reference[(size_t) (b - low)]);

            run = distance / (high - low) * dbPerLn > 4.5 ? run + 1 : 0;

            if (run == holdFrames)
                return std::max (0.0, (i - holdFrames - 1) * framePeriodMs);
        }

        return 0;
    }

    /** The same path in a string no other thread holds.

        Voicebank entries are shared by every render thread, and JUCE's file calls are not
        safe on a shared path: turning it into Windows text (toWideCharPointer) writes that
        text into the string's own memory. Two threads doing it at once corrupt the heap.
        So file work on a voicebank sound always goes through a private copy. */
    juce::File privateCopy (const juce::File& file)
    {
        return juce::File (juce::String::fromUTF8 (file.getFullPathName().toRawUTF8()));
    }

    std::string keyFor (const OtoEntry& oto)
    {
        const auto file = privateCopy (oto.file);
        return (file.getFullPathName() + "|" + juce::String (file.getLastModificationTime().toMilliseconds())
                + "|" + juce::String (oto.offset) + "|" + juce::String (oto.cutoff)).toStdString();
    }
}

//==============================================================================
std::shared_ptr<const SoundAnalysis> AnalysisCache::analyse (const OtoEntry& oto)
{
    // First learn the file's length (a positive cutoff counts from the end), then read the
    // sound with a little context either side.
    const auto file = privateCopy (oto.file);
    double fileLengthMs = 0;
    readMono (file, 0, 0, &fileLengthMs); // reads nothing; sets the length if the file opens

    if (fileLengthMs <= 0)
        return nullptr;

    const auto lengthMs = oto.lengthMs (fileLengthMs);

    if (lengthMs < framePeriodMs * 2)
        return nullptr;

    const auto readStart = std::max (0.0, oto.offset - marginMs);
    const auto leadMs = oto.offset - readStart;
    auto x = readMono (file, readStart, oto.offset + lengthMs + marginMs, &fileLengthMs);

    if (x.size() < 64)
        return nullptr;

    const auto fs = (int) voiceSampleRate;
    const auto length = (int) x.size();

    HarvestOption harvest;
    InitializeHarvestOption (&harvest);
    harvest.frame_period = framePeriodMs;
    harvest.f0_floor = 70.0;
    harvest.f0_ceil = 1000.0;

    const auto allFrames = GetSamplesForHarvest (fs, length, framePeriodMs);
    std::vector<double> times ((size_t) allFrames), f0 ((size_t) allFrames);
    Harvest (x.data(), length, fs, &harvest, times.data(), f0.data());
    repairVoicing (x, fs, times, f0);

    CheapTrickOption cheapTrick;
    InitializeCheapTrickOption (fs, &cheapTrick);
    const auto fftSize = cheapTrick.fft_size;
    const auto bins = fftSize / 2 + 1;

    std::vector<double> spectrumData ((size_t) allFrames * (size_t) bins), aperiodicityData ((size_t) allFrames * (size_t) bins);
    std::vector<double*> spectrumRows ((size_t) allFrames), aperiodicityRows ((size_t) allFrames);

    for (int i = 0; i < allFrames; ++i)
    {
        spectrumRows[(size_t) i] = spectrumData.data() + (size_t) i * (size_t) bins;
        aperiodicityRows[(size_t) i] = aperiodicityData.data() + (size_t) i * (size_t) bins;
    }

    CheapTrick (x.data(), length, fs, times.data(), f0.data(), allFrames, &cheapTrick, spectrumRows.data());

    // D4C's own voiced/unvoiced test ("LoveTrain") turns a whole frame into pure noise when it
    // decides the frame isn't voiced. In the consonant that is right (an "s" or "k" burst that
    // the pitch tracker wrongly calls voiced would otherwise buzz). In the vowel it can be badly
    // wrong: on some sounds (Teto's すぃ, うぃ, ずぃ) it decided that across a clearly voiced
    // vowel, which then sang as a hoarse whisper. So the test is switched off (threshold 0,
    // WORLD's documented way) everywhere, and only the consonant's frames get its verdict.
    //
    // Even there it is only trusted where the recording isn't plainly periodic. A VCV sound's
    // consonant area runs into its vowel (Teto's "i り" and "a うぃ"), and the test called the
    // first 60-90 ms of those vowels unvoiced: sung as a noise burst, it sounded like the voice
    // cracking ("sweet", the last "り" of Sakura, 21 Oct 2026).
    D4COption d4c;
    InitializeD4COption (&d4c);
    const auto vowelFrame = juce::jlimit (0, allFrames, (int) std::ceil ((leadMs + oto.consonant) / framePeriodMs));

    const auto testThreshold = d4c.threshold;
    d4c.threshold = 0.0;
    D4C (x.data(), length, fs, times.data(), f0.data(), allFrames, fftSize, &d4c, aperiodicityRows.data());

    if (vowelFrame > 0)
    {
        d4c.threshold = testThreshold;
        std::vector<double> testedData ((size_t) vowelFrame * (size_t) bins);
        std::vector<double*> testedRows ((size_t) vowelFrame);
        for (int i = 0; i < vowelFrame; ++i)
            testedRows[(size_t) i] = testedData.data() + (size_t) i * (size_t) bins;

        D4C (x.data(), length, fs, times.data(), f0.data(), vowelFrame, fftSize, &d4c, testedRows.data());

        for (int i = 0; i < vowelFrame; ++i)
            if (testedRows[(size_t) i][bins / 4] > 0.999 && periodicity (x, fs, times[(size_t) i], f0[(size_t) i]) < 0.5)
                std::copy (testedRows[(size_t) i], testedRows[(size_t) i] + bins, aperiodicityRows[(size_t) i]);
    }

    // Keep only the frames of the sound itself (drop the context margins).
    const auto firstFrame = juce::jlimit (0, allFrames - 1, (int) std::lround (leadMs / framePeriodMs));
    const auto frames = juce::jlimit (1, allFrames - firstFrame, (int) std::ceil (lengthMs / framePeriodMs) + 1);

    auto result = std::make_shared<SoundAnalysis>();
    result->frames = frames;
    result->bins = bins;
    result->fftSize = fftSize;
    result->lengthMs = lengthMs;
    result->f0.assign (f0.begin() + firstFrame, f0.begin() + firstFrame + frames);
    result->logSpectrum.resize ((size_t) frames * (size_t) bins);
    result->aperiodicity.resize ((size_t) frames * (size_t) bins);

    for (int i = 0; i < frames; ++i)
    {
        const auto* sp = spectrumRows[(size_t) (firstFrame + i)];
        const auto* ap = aperiodicityRows[(size_t) (firstFrame + i)];
        auto* logOut = result->logSpectrum.data() + (size_t) i * (size_t) bins;
        auto* apOut = result->aperiodicity.data() + (size_t) i * (size_t) bins;

        for (int b = 0; b < bins; ++b)
        {
            logOut[b] = (float) std::log (std::max (sp[b], 1e-16));
            apOut[b] = (float) ap[b];
        }
    }

    std::vector<double> voiced;
    for (auto hz : result->f0)
        if (hz > 0)
            voiced.push_back (hz);

    if (! voiced.empty())
    {
        std::nth_element (voiced.begin(), voiced.begin() + (std::ptrdiff_t) (voiced.size() / 2), voiced.end());
        result->medianF0 = voiced[voiced.size() / 2];
    }

    result->leadInEndMs = leadInEnd (*result, oto.preutterance);

    // Its level: 20 ms windows of the sound itself, voiced ones only (the pitch tracker's verdict
    // at each window's middle), loud end (90th percentile), so a vowel's level isn't pulled down
    // by its consonant or a fade.
    {
        const auto window = (size_t) (0.02 * voiceSampleRate);
        const auto from = (size_t) (leadMs / 1000.0 * voiceSampleRate);
        const auto to = std::min (x.size(), from + (size_t) (lengthMs / 1000.0 * voiceSampleRate));
        std::vector<double> levels;

        for (auto at = from; at + window <= to; at += window)
        {
            const auto frame = (size_t) std::lround (((double) at + 0.5 * (double) window) / voiceSampleRate / frameSeconds);

            if (frame >= f0.size() || f0[frame] <= 0)
                continue;

            double sum = 0;
            for (auto i = at; i < at + window; ++i)
                sum += x[i] * x[i];

            levels.push_back (std::sqrt (sum / (double) window));
        }

        if (levels.size() >= 3)
        {
            const auto k = (size_t) std::floor (0.9 * (double) (levels.size() - 1));
            std::nth_element (levels.begin(), levels.begin() + (std::ptrdiff_t) k, levels.end());
            result->levelDb = juce::Decibels::gainToDecibels (levels[k], -120.0);
        }
    }

    return result;
}

double levelGainDb (double levelDb)
{
    if (std::isnan (levelDb))
        return 0.0;

    return juce::jlimit (-levelMaxCutDb, levelMaxBoostDb, levelTargetDb - levelDb);
}

std::shared_ptr<const SoundAnalysis> AnalysisCache::get (const OtoEntry& oto)
{
    const auto key = keyFor (oto);
    std::promise<std::shared_ptr<const SoundAnalysis>> promise;
    std::shared_future<std::shared_ptr<const SoundAnalysis>> future;
    bool mine = false;

    {
        const std::scoped_lock sl (lock);

        if (auto it = slots.find (key); it != slots.end())
        {
            recent.splice (recent.begin(), recent, it->second.lru);
            future = it->second.result;
        }
        else
        {
            future = promise.get_future().share();
            recent.push_front (key);
            slots.emplace (key, Slot { future, 0, false, recent.begin() });
            mine = true;
        }
    }

    if (! mine)
        return future.get();

    std::shared_ptr<const SoundAnalysis> result;

    try
    {
        result = analyse (oto);
    }
    catch (...)
    {
        result = nullptr;
    }

    promise.set_value (result);

    const std::scoped_lock sl (lock);

    if (auto it = slots.find (key); it != slots.end())
    {
        it->second.ready = true;
        it->second.bytes = result != nullptr ? result->bytes() : 0;
        total += it->second.bytes;
    }

    // Over the limit: forget the least recently used finished analyses.
    for (auto it = recent.end(); total > limit && it != recent.begin();)
    {
        --it;
        auto slot = slots.find (*it);

        if (slot == slots.end() || ! slot->second.ready || *it == key)
            continue;

        total -= slot->second.bytes;
        slots.erase (slot);
        it = recent.erase (it);
    }

    return result;
}

size_t AnalysisCache::bytesUsed() const
{
    const std::scoped_lock sl (lock);
    return total;
}

//==============================================================================
namespace
{
    /** The note sounding at t (before the first note: the first; after the last: the last). */
    size_t noteAt (const Phrase& phrase, double t)
    {
        size_t index = 0;
        while (index + 1 < phrase.size() && phrase[index + 1].start <= t)
            ++index;

        return index;
    }
}

double basePitchAt (const Phrase& phrase, double t, float strength)
{
    if (phrase.empty())
        return 60.0;

    // Each change of note adds its own step, from none of it to all of it, so where one note's glide
    // is still settling as the next one's begins (short notes, long glides) the pitch moves smoothly
    // through both.
    auto pitch = (double) phrase.front().pitch;

    // Glide into a new note: starts a little before it (the singer anticipates) and settles after.
    for (size_t j = 1; j < phrase.size(); ++j)
    {
        const auto& before = phrase[j - 1];
        const auto& note = phrase[j];

        if (before.pitch == note.pitch)
            continue;

        double lead, settle;

        if (note.expression.glide >= 0)
        {
            // The note's own glide time, split the way the automatic one is (5 : 8).
            lead = std::min ((double) note.expression.glide * 5.0 / 13.0, before.length());
            settle = std::min ((double) note.expression.glide * 8.0 / 13.0, note.length());
        }
        else
        {
            lead = std::min (0.05, 0.3 * before.length()) * strength;
            settle = std::min (0.08, 0.3 * note.length()) * strength;
        }

        const auto from = note.start - lead, to = note.start + settle;

        const auto done = to > from ? smoothstep ((t - from) / (to - from)) : t >= note.start ? 1.0 : 0.0;
        pitch += (note.pitch - before.pitch) * done;
    }

    return pitch;
}

double pitchAt (const Phrase& phrase, double t, float strength)
{
    auto pitch = basePitchAt (phrase, t, strength);

    if (phrase.empty())
        return pitch;

    // Vibrato: automatic on long notes (begins after the note has settled, fades in, 5.6 Hz,
    // ±0.22 semitones), or as the note sets it.
    const auto& note = phrase[noteAt (phrase, t)];
    const auto& e = note.expression;
    const auto automatic = e.vibratoDepth < 0;

    if ((automatic && note.length() < 0.45) || ! (t >= note.start && t < note.end))
        return pitch;

    const auto onset = note.start + (e.vibratoDelay >= 0 ? (double) e.vibratoDelay : std::min (0.3, 0.5 * note.length()));
    const auto rate = e.vibratoRate > 0 ? (double) e.vibratoRate : 5.6;
    const auto maxDepth = automatic ? 0.22 * strength : (double) e.vibratoDepth;

    if (t > onset && maxDepth > 0)
    {
        const auto depth = maxDepth * smoothstep ((t - onset) / 0.2) * smoothstep ((note.end - t) / 0.06);
        pitch += depth * std::sin (juce::MathConstants<double>::twoPi * rate * (t - onset));
    }

    return pitch;
}

namespace
{
    /** Where one sound sits in a phrase (seconds on the timeline) and how it fades. */
    struct Placement
    {
        std::shared_ptr<const SoundAnalysis> sound;
        double begin = 0, end = 0;      // the stretch of timeline it covers
        double fadeIn = 0, fadeOut = 0; // crossfade lengths at either end
        double consonant = 0;           // seconds that play unstretched
        double skip = 0;                // seconds of the recording left out at its start
        /** A lead the user changed (SoundEdit::leadMs): the recording's lead (`recordedLead`, from
            its start to where its vowel lands on the note) plays over `lead` seconds instead,
            stretched or squeezed, so the consonant starts earlier or later and the vowel still
            lands on the note. Equal when unchanged. */
        double lead = 0, recordedLead = 0;
        size_t firstNote = 0, lastNote = 0;
    };

    /** How far a changed lead may squeeze the recording's own (it stays a consonant). */
    constexpr double maxLeadSqueeze = 4.0;

    /** How long a consonant-only sound goes on past the point where its vowel would start. */
    constexpr double consonantTail = 0.03;

    /** Empty if `cancel` became true: placing analyses every sound not yet in the cache (the
        slow part of a first render, seconds per phrase), so it checks between sounds. A render
        that was cancelled must end soon: its engine waits for it before closing (~VocalEngine). */
    std::vector<Placement> place (const Phrase& phrase, const std::vector<Unit>& units, AnalysisCache& cache,
                                  const std::atomic<bool>* cancel)
    {
        std::vector<Placement> placed;
        const auto cancelled = [cancel] { return cancel != nullptr && cancel->load(); };

        // Each sound's anchor is where its vowel starts: its note's start (UTAU's convention).
        // A consonant-only sound stops just after it.
        std::vector<double> anchor;
        for (const auto& unit : units)
            anchor.push_back (phrase[unit.firstNote].start);

        // Preutterance and overlap as UTAU uses them, shortened when the previous note is
        // too short to give its time away (fast passages). After a consonant-only sound, the
        // whole gap since it can be used: it was placed to stop where this one's consonant starts.
        // A shortened sound skips the start of its recording (as OpenUtau does), so its vowel
        // still lands on the note. Played from the start instead, the lead-in left over (the
        // previous vowel of a VCV sound such as "i ずぃ") would be sung on this note's pitch:
        // "amazing" came out as "ama-i-zing" with a crack on the extra "i".
        struct Timing { double pre, overlap, skip, recordedPre; };
        std::vector<Timing> timing;

        for (size_t u = 0; u < units.size(); ++u)
        {
            const auto* oto = units[u].oto;
            auto pre = oto != nullptr ? oto->preutterance / 1000.0 : 0.0;
            auto overlap = oto != nullptr ? oto->overlap / 1000.0 : 0.0;
            double skip = 0;

            // A borrowed VCV sound starts at its consonant: the vowel it was joined from is left
            // out, so it starts fresh like "- さ" would. Where that vowel ends is measured
            // (SoundAnalysis::leadInEndMs); the oto's overlap is the fallback, but it often ends
            // before the vowel does. Some consonant always stays.
            if (units[u].borrowed && overlap > 0 && overlap < pre)
            {
                if (cancelled())
                    return {};

                const auto sound = cache.get (*oto);
                const auto leadIn = sound != nullptr && sound->leadInEndMs > 0 ? sound->leadInEndMs / 1000.0 : overlap;
                skip = juce::jlimit (overlap, std::max (overlap, pre - 0.04), leadIn);
                pre -= skip;
                overlap = 0;
            }

            if (u > 0)
            {
                const auto previousLength = anchor[u] - anchor[u - 1];
                // (A consonant-only sound right before may also be cut short: a final "t"
                // before the next word's consonant is barely released, as in speech.)
                const auto maxPre = units[u - 1].consonantOnly
                                      ? std::max (previousLength, 0.5 * (anchor[u] - (anchor[u - 1] - timing[u - 1].pre)))
                                      : 0.5 * previousLength;

                if (pre > maxPre && pre > 0)
                {
                    overlap *= maxPre / pre;
                    skip += pre - std::max (0.0, maxPre);
                    pre = maxPre;
                }
            }

            timing.push_back ({ std::max (0.0, pre), std::max (0.0, overlap), skip, std::max (0.0, pre) });
        }

        // The user's edits (the Vocal Editor's phoneme strip), on top of the automatic timing. A
        // lead never reaches back past the previous note's start; a sound with no lead of its own
        // (a plain vowel) has no consonant to stretch, so its lead stays. A crossfade stays
        // within the sound's lead.
        for (size_t u = 0; u < units.size(); ++u)
        {
            const auto& sounds = phrase[units[u].firstNote].sounds;

            if (sounds.empty())
                continue;

            const auto& edit = sounds.front();
            auto& t = timing[u];

            if (edit.leadMs != 0 && t.pre >= 0.005)
            {
                const auto latest = u > 0 ? anchor[u] - anchor[u - 1] - 0.01 : 1.0;
                const auto wanted = t.pre + edit.leadMs / 1000.0;
                t.pre = juce::jlimit (t.pre / maxLeadSqueeze, std::max (t.pre, latest), wanted);
            }

            if (edit.overlapMs != 0)
                t.overlap = juce::jlimit (0.0, std::max (0.005, t.pre), t.overlap + edit.overlapMs / 1000.0);
        }

        for (size_t u = 0; u < units.size(); ++u)
        {
            if (cancelled())
                return {};

            Placement p;
            p.firstNote = units[u].firstNote;
            p.lastNote = units[u].lastNote;
            p.sound = units[u].oto != nullptr ? cache.get (*units[u].oto) : nullptr;
            p.skip = p.sound != nullptr ? std::min (timing[u].skip, std::max (0.0, p.sound->lengthMs / 1000.0 - 2 * frameSeconds)) : 0.0;
            p.consonant = std::max (0.0, (units[u].oto != nullptr ? units[u].oto->consonant / 1000.0 : 0.0) - p.skip);

            const auto start = anchor[u];
            p.begin = start - timing[u].pre;
            p.lead = timing[u].pre;
            p.recordedLead = timing[u].recordedPre;
            p.fadeIn = std::max (0.005, timing[u].overlap);

            if (u + 1 < units.size())
            {
                const auto nextBegin = anchor[u + 1] - timing[u + 1].pre;
                p.fadeOut = std::max (0.005, timing[u + 1].overlap);
                p.end = nextBegin + p.fadeOut;
            }
            else
            {
                p.fadeOut = releaseSeconds;
                p.end = phrase[p.lastNote].end + releaseSeconds * 0.5;
            }

            if (units[u].consonantOnly)
            {
                // Stop just after the consonant, fading out over the start of the vowel.
                p.end = std::min (p.end, start + consonantTail);
                p.fadeOut = std::min (p.fadeOut, consonantTail);
                p.end = std::max (p.end, p.begin + 0.01);
            }
            else
            {
                p.end = std::max ({ p.end, start + 0.02, p.begin + 0.03 });
            }

            placed.push_back (std::move (p));
        }

        return placed;
    }

    /** Which point of the recording plays at `t`: after the skipped start, the consonant 1:1,
        then the rest stretched (never squeezed) to fill the placement. */
    double sourceSeconds (const Placement& p, double t)
    {
        const auto length = p.sound->lengthMs / 1000.0;
        const auto available = length - p.skip;
        auto into = t - p.begin;

        // A changed lead: the recording's lead plays over the new one, the rest follows as before.
        if (p.lead != p.recordedLead && p.lead > 0)
            into = into < p.lead ? into * (p.recordedLead / p.lead) : into - (p.lead - p.recordedLead);

        const auto consonant = std::min (p.consonant, available);
        const auto needed = p.end - p.begin - (p.lead - p.recordedLead); // in the recording's time, as `into`

        double source = into;

        if (into > consonant && needed > consonant)
        {
            const auto stretchable = std::max (frameSeconds, available - consonant);
            const auto toFill = needed - consonant;
            source = consonant + (into - consonant) * std::min (1.0, stretchable / toFill);
        }

        return juce::jlimit (0.0, std::max (0.0, length - frameSeconds), p.skip + source);
    }
}

namespace
{
    constexpr double lnPerDb = 0.230258509299404568; // ln (10) / 10: dB to natural-log power

    /** Applies the drawn expression to one frame (log power spectrum and aperiodicity,
        both per FFT bin). Each control is skipped when it is 0, so an undrawn curve
        leaves the sound exactly as it was.

        Plain terms:
        - volume scales the level (dB).
        - gender stretches the spectral envelope along the frequency axis: the vowel's
          resonances (formants) move down for a deeper voice, up for a younger one, while
          the sung pitch stays put. 1 = a quarter of an octave.
        - tension tilts the spectrum: more high frequencies (pressed, bright) or fewer
          (soft, dark), at up to 6 dB per octave around 1 kHz, keeping the loudness.
        - breath turns more of the voice into noise (aperiodicity), mostly in the highs,
          or less of it for a cleaner tone. */
    void shapeFrame (std::vector<double>& logPower, std::vector<double>& aperiodicity, std::vector<double>& scratch,
                     int fftSize, float volumeDb, float gender, float tension, float breath)
    {
        const auto bins = (int) logPower.size();
        const auto hzPerBin = voiceSampleRate / fftSize;

        if (gender != 0.0f)
        {
            const auto ratio = std::pow (2.0, 0.25 * juce::jlimit (-1.0f, 1.0f, gender));

            for (auto* v : { &logPower, &aperiodicity })
            {
                for (int b = 0; b < bins; ++b)
                {
                    const auto source = std::min (b * ratio, (double) (bins - 1));
                    const auto i0 = (int) source;
                    const auto i1 = std::min (bins - 1, i0 + 1);
                    scratch[(size_t) b] = (*v)[(size_t) i0] + (source - i0) * ((*v)[(size_t) i1] - (*v)[(size_t) i0]);
                }

                std::copy (scratch.begin(), scratch.end(), v->begin());
            }
        }

        if (tension != 0.0f)
        {
            const auto amount = (double) juce::jlimit (-1.0f, 1.0f, tension);
            double before = 0, after = 0;

            for (int b = 1; b < bins; ++b)
            {
                const auto octaves = juce::jlimit (-3.0, 3.0, std::log2 (b * hzPerBin / 1000.0));
                before += std::exp (logPower[(size_t) b]);
                logPower[(size_t) b] += amount * 6.0 * octaves * lnPerDb;
                after += std::exp (logPower[(size_t) b]);
            }

            const auto keepLoudness = after > 0 && before > 0 ? std::log (before / after) : 0.0;

            for (auto& v : logPower)
                v += keepLoudness;

            // A pressed voice is also a little less breathy; a soft one a little more.
            for (auto& a : aperiodicity)
                a = amount > 0 ? a * (1.0 - 0.4 * amount) : a + (-amount) * 0.25 * (1.0 - a);
        }

        if (breath != 0.0f)
        {
            const auto amount = (double) juce::jlimit (-1.0f, 1.0f, breath);

            for (int b = 0; b < bins; ++b)
            {
                auto& a = aperiodicity[(size_t) b];

                if (amount > 0)
                    a += amount * (1.0 - a) * (0.35 + 0.65 * smoothstep ((b * hzPerBin - 500.0) / 3000.0));
                else
                    a *= 1.0 + 0.8 * amount;
            }
        }

        if (volumeDb != 0.0f)
            for (auto& v : logPower)
                v += juce::jlimit (-48.0f, 24.0f, volumeDb) * lnPerDb;
    }
}

RenderedPhrase renderPhrase (const Voicebank& bank, const Phrase& phrase, AnalysisCache& cache, juce::StringArray& missing,
                             const std::atomic<bool>* cancel)
{
    return renderPhrase (bank, phrase, Expression{}, cache, missing, cancel);
}

RenderedPhrase renderPhrase (const Voicebank& bank, const Phrase& phrase, const Expression& expression, AnalysisCache& cache,
                             juce::StringArray& missing, const std::atomic<bool>* cancel)
{
    RenderedPhrase result;

    if (phrase.empty())
        return result;

    const auto units = phonemize (bank, phrase, missing);
    const auto placed = place (phrase, units, cache, cancel);

    if (placed.size() != units.size())
        return {}; // cancelled

    for (size_t u = 0; u < units.size(); ++u)
        result.phonemes.push_back ({ units[u].firstNote, units[u].oto != nullptr ? units[u].alias : juce::String(), placed[u].begin,
                                     u > 0 ? placed[u].fadeIn : 0.0 });

    for (size_t u = 0; u < units.size(); ++u)
    {
        if (units[u].oto == nullptr || placed[u].sound != nullptr)
            continue;

        const auto file = privateCopy (units[u].oto->file);
        UnplayableSound sound { phrase[units[u].firstNote].lyric.trim(), file.getFullPathName(), ! file.existsAsFile() };

        if (std::find (result.unplayable.begin(), result.unplayable.end(), sound) == result.unplayable.end())
            result.unplayable.push_back (std::move (sound));
    }

    int bins = 0, fftSize = 0;
    for (const auto& p : placed)
        if (p.sound != nullptr)
            bins = p.sound->bins, fftSize = p.sound->fftSize;

    if (bins == 0 || (cancel != nullptr && cancel->load()))
        return result;

    auto begin = phrase.front().start, end = phrase.back().end;
    for (const auto& p : placed)
        begin = std::min (begin, p.begin), end = std::max (end, p.end);

    begin -= 0.01;
    end += 0.01;

    const auto frames = (int) std::ceil ((end - begin) / frameSeconds) + 1;
    std::vector<double> f0 ((size_t) frames, 0.0);
    std::vector<double> spectrumData ((size_t) frames * (size_t) bins), aperiodicityData ((size_t) frames * (size_t) bins);
    std::vector<double*> spectrumRows ((size_t) frames), aperiodicityRows ((size_t) frames);
    std::vector<double> logMix ((size_t) bins), apMix ((size_t) bins);
    std::vector<double> logFrame ((size_t) bins), apFrame ((size_t) bins), warped ((size_t) bins);
    const auto strength = expression.strength;

    result.basePitch.resize ((size_t) frames);
    result.pitch.resize ((size_t) frames);

    for (int k = 0; k < frames; ++k)
    {
        if (cancel != nullptr && (k & 255) == 0 && cancel->load())
            return {};

        const auto t = begin + k * frameSeconds;
        const auto drawnPitch = expression[Param::pitch].valueAt (t) / 100.0;
        const auto sungPitch = pitchAt (phrase, t, strength) + drawnPitch;
        result.basePitch[(size_t) k] = (float) basePitchAt (phrase, t, strength);
        result.pitch[(size_t) k] = (float) sungPitch;

        auto* sp = spectrumRows[(size_t) k] = spectrumData.data() + (size_t) k * (size_t) bins;
        auto* ap = aperiodicityRows[(size_t) k] = aperiodicityData.data() + (size_t) k * (size_t) bins;

        std::fill (logMix.begin(), logMix.end(), 0.0);
        std::fill (apMix.begin(), apMix.end(), 0.0);
        double weightSum = 0, voicedWeight = 0, deviation = 0;

        for (const auto& p : placed)
        {
            if (p.sound == nullptr || t < p.begin || t >= p.end)
                continue;

            const auto weight = std::min (1.0, (t - p.begin) / p.fadeIn) * std::min (1.0, (p.end - t) / p.fadeOut);

            if (weight <= 0)
                continue;

            const auto& s = *p.sound;
            const auto position = sourceSeconds (p, t) / frameSeconds;
            const auto i0 = juce::jlimit (0, s.frames - 1, (int) std::floor (position));
            const auto i1 = std::min (s.frames - 1, i0 + 1);
            const auto frac = (float) juce::jlimit (0.0, 1.0, position - i0);

            // The note being sung at t gives the loudness (MIDI velocity), on top of the sound's
            // levelling (levelGainDb). Both are amplitude gains on a power spectrum: 2 ln(gain).
            auto noteIndex = p.firstNote;
            while (noteIndex < p.lastNote && phrase[noteIndex + 1].start <= t)
                ++noteIndex;
            const auto logGain = 2.0 * std::log (std::max (0.01f, phrase[noteIndex].velocity))
                               + 2.0 * std::log (juce::Decibels::decibelsToGain (levelGainDb (s.levelDb)));

            const auto* l0 = s.logSpectrum.data() + (size_t) i0 * (size_t) s.bins;
            const auto* l1 = s.logSpectrum.data() + (size_t) i1 * (size_t) s.bins;
            const auto* a0 = s.aperiodicity.data() + (size_t) i0 * (size_t) s.bins;
            const auto* a1 = s.aperiodicity.data() + (size_t) i1 * (size_t) s.bins;

            for (int b = 0; b < bins; ++b)
            {
                logMix[(size_t) b] += weight * (l0[b] + frac * (l1[b] - l0[b]) + logGain);
                apMix[(size_t) b] += weight * (a0[b] + frac * (a1[b] - a0[b]));
            }

            const auto sourceF0 = s.f0[(size_t) (frac < 0.5f ? i0 : i1)];

            if (sourceF0 > 0)
            {
                voicedWeight += weight;

                // Half of the recording's own wobble around its pitch keeps it alive.
                if (s.medianF0 > 0)
                    deviation += weight * 0.5 * strength * juce::jlimit (-1.0, 1.0, 12.0 * std::log2 (sourceF0 / s.medianF0));
            }

            weightSum += weight;
        }

        if (weightSum <= 1e-9)
        {
            std::fill (sp, sp + bins, std::exp (silentLogPower));
            std::fill (ap, ap + bins, 1.0);
            continue;
        }

        // Blend in the log domain (a crossfade between two vowels passes through the shapes in
        // between); a fade from silence lowers the level instead.
        const auto level = 2.0 * std::log (std::min (1.0, weightSum));

        for (int b = 0; b < bins; ++b)
        {
            logFrame[(size_t) b] = logMix[(size_t) b] / weightSum + level;
            apFrame[(size_t) b] = juce::jlimit (0.0, 1.0, apMix[(size_t) b] / weightSum);
        }

        shapeFrame (logFrame, apFrame, warped, fftSize,
                    expression[Param::volume].valueAt (t), expression[Param::gender].valueAt (t),
                    expression[Param::tension].valueAt (t), expression[Param::breath].valueAt (t));

        for (int b = 0; b < bins; ++b)
        {
            sp[b] = std::exp (logFrame[(size_t) b]);
            ap[b] = apFrame[(size_t) b];
        }

        if (voicedWeight >= 0.5 * weightSum)
            f0[(size_t) k] = midiToHz (sungPitch + deviation / voicedWeight);
    }

    if (cancel != nullptr && cancel->load())
        return {};

    const auto fs = (int) voiceSampleRate;
    const auto outLength = (int) ((frames - 1) * frameSeconds * fs) + 1;
    std::vector<double> y ((size_t) outLength, 0.0);
    Synthesis (f0.data(), frames, spectrumRows.data(), aperiodicityRows.data(), fftSize, framePeriodMs, fs, outLength, y.data());

    result.start = begin;
    result.audio.setSize (1, outLength);
    auto* out = result.audio.getWritePointer (0);

    for (int i = 0; i < outLength; ++i)
        out[i] = (float) y[(size_t) i];

    // Never start or end on a click.
    const auto edge = std::min (outLength / 2, (int) (0.005 * fs));
    result.audio.applyGainRamp (0, edge, 0.0f, 1.0f);
    result.audio.applyGainRamp (outLength - edge, edge, 1.0f, 0.0f);
    return result;
}

} // namespace label::vocal
