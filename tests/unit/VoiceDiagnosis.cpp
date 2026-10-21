// A diagnostic, not a test: measures how a real voicebank comes out of Label's renderer.
// Runs only when pointed at a voicebank folder (Label never ships voices):
//   LABEL_DIAGNOSE_VOICE=<folder>  renders two demo melodies and reports, per phrase, frames where
//                                  the sung pitch is missing or wrong, and per sound used, its
//                                  pitch-tracking jumps, unvoiced frames and noise (aperiodicity)
//   LABEL_DIAGNOSE_OUT=<folder>    also writes each rendered phrase as a WAV there
//   LABEL_DIAGNOSE_ALL=<folder>    analyses every sound in the bank and lists the noisy ones
// e.g. LABEL_DIAGNOSE_VOICE=<bank> LabelTests -tc="voice diagnosis*"
// (Found the D4C problem of 18 Oct 2026: すぃ measured 0.99 noise; now 0.04 like the rest.)
// Note: the pitch tracker misreads some clean high notes (around D5); check those by ear or
// with a periodicity measure before blaming the renderer.
#include "TestHelpers.h"
#include "vocal/english/English.h"
#include "vocal/utau/Kana.h"
#include "vocal/utau/Phonemizer.h"
#include "vocal/utau/Synthesizer.h"
#include "vocal/utau/TextEncoding.h"
#include "vocal/utau/Voicebank.h"
#include <world/harvest.h>
#include <iostream>

namespace label::test
{

using namespace label::vocal;

namespace
{
    juce::File diagnoseFolder()
    {
        return juce::File (juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_VOICE", {}));
    }

    struct SoundStats
    {
        int frames = 0, unvoiced = 0, jumps = 0, far = 0;
        double noise = 0;
    };

    /** Over the stretchable part of a sound (after its consonant). */
    SoundStats statsFor (const OtoEntry& oto, const SoundAnalysis& s)
    {
        SoundStats st;
        const auto first = juce::jlimit (0, s.frames, (int) std::ceil (oto.consonant / framePeriodMs));
        const auto hzPerBin = voiceSampleRate / s.fftSize;

        for (int i = first; i < s.frames; ++i)
        {
            ++st.frames;
            const auto hz = s.f0[(size_t) i];

            if (hz <= 0)
            {
                ++st.unvoiced;
                continue;
            }

            if (i > first && s.f0[(size_t) i - 1] > 0 && std::abs (std::log2 (hz / s.f0[(size_t) i - 1])) > 0.4)
                ++st.jumps;

            if (s.medianF0 > 0 && std::abs (12.0 * std::log2 (hz / s.medianF0)) > 2.0)
                ++st.far;

            double sum = 0;
            int count = 0;
            for (int b = (int) (500 / hzPerBin); b < (int) (4000 / hzPerBin); ++b, ++count)
                sum += s.aperiodicity[(size_t) i * (size_t) s.bins + (size_t) b];
            st.noise += sum / count;
        }

        if (st.frames > st.unvoiced)
            st.noise /= (st.frames - st.unvoiced);

        return st;
    }

    /** Output frames inside notes where the sung pitch isn't there (unvoiced or off by more
        than a semitone). */
    std::pair<int, int> outputErrors (const RenderedPhrase& r, const Phrase& phrase)
    {
        const auto count = r.audio.getNumSamples();
        std::vector<double> x ((size_t) count);
        for (int i = 0; i < count; ++i)
            x[(size_t) i] = r.audio.getSample (0, i);

        HarvestOption option;
        InitializeHarvestOption (&option);
        option.frame_period = framePeriodMs;
        option.f0_floor = 70;
        option.f0_ceil = 1000;
        const auto frames = GetSamplesForHarvest ((int) voiceSampleRate, count, framePeriodMs);
        std::vector<double> times ((size_t) frames), f0 ((size_t) frames);
        Harvest (x.data(), count, (int) voiceSampleRate, &option, times.data(), f0.data());

        int inside = 0, bad = 0;

        for (int k = 0; k < frames && k < (int) r.pitch.size(); ++k)
        {
            const auto t = r.start + k * framePeriodMs / 1000.0;
            bool sung = false;
            for (const auto& n : phrase)
                if (t > n.start + 0.06 && t < n.end - 0.06)
                    sung = true;

            if (! sung)
                continue;

            ++inside;
            const auto want = 440.0 * std::pow (2.0, (r.pitch[(size_t) k] - 69.0) / 12.0);

            if (f0[(size_t) k] <= 0 || std::abs (12.0 * std::log2 (f0[(size_t) k] / want)) > 1.0)
                ++bad;
        }

        return { inside, bad };
    }

    VocalNote sung (double start, double end, int pitch, const juce::String& lyric)
    {
        return { start, end, pitch, lyric, 1.0f };
    }
}

TEST_CASE ("voice diagnosis: a real voicebank's sounds and phrases")
{
    const auto folder = diagnoseFolder();

    if (! folder.isDirectory())
        return;

    juce::String error;
    auto bank = Voicebank::load (folder, error);
    REQUIRE_MESSAGE (bank != nullptr, error);

    AnalysisCache cache;

    // Two demo melodies (Sakura in kana, Amazing Grace in English), 72 and 76 BPM.
    struct Line { double beat; std::vector<std::tuple<int, double, const char*>> notes; bool english; };
    const std::vector<Line> songs {
        { 60.0 / 72, { { 69, 1, "さ" }, { 69, 1, "く" }, { 71, 1.5, "ら" }, { 69, 1, "さ" }, { 69, 1, "く" }, { 71, 1.5, "ら" },
                       { 69, 1, "や" }, { 71, 1, "よ" }, { 72, 1, "い" }, { 71, 1, "の" }, { 69, 1, "そ" }, { 71, 0.5, "ら" },
                       { 64, 1, "み" }, { 60, 1, "わ" }, { 64, 1, "た" }, { 65, 1, "す" }, { 64, 1, "か" }, { 64, 0.5, "ぎ" }, { 59, 1.5, "り" } }, false },
        { 60.0 / 76, { { 62, 1, "Amazing" }, { 67, 2, "+" }, { 71, 0.5, "+" }, { 67, 0.5, "+" }, { 71, 2, "grace" }, { 69, 1, "how" },
                       { 67, 2, "sweet" }, { 64, 1, "the" }, { 62, 2, "sound" }, { 62, 1, "that" }, { 67, 2, "saved" },
                       { 71, 0.5, "a" }, { 71, 2, "wretch" }, { 69, 1, "like" }, { 74, 4, "me" } }, true },
        { 60.0 / 76, { { 67, 2, "blind" }, { 71, 0.5, "but" }, { 71, 2, "now" }, { 69, 1, "I" }, { 67, 6, "see" } }, true },
    };

    std::map<juce::String, int> used;

    for (const auto& song : songs)
    {
        std::vector<VocalNote> notes;
        double at = 0.5;
        for (const auto& [pitch, beats, lyric] : song.notes)
        {
            notes.push_back (sung (at, at + beats * song.beat, pitch, juce::String::fromUTF8 (lyric)));
            at += beats * song.beat;
        }

        if (song.english)
            notes = english::toJapanese (notes, *bank);

        for (auto& phrase : splitPhrases (notes))
        {
            juce::StringArray missing;
            const auto rendered = renderPhrase (*bank, phrase, cache, missing);
            const auto [inside, bad] = outputErrors (rendered, phrase);
            static int phraseNumber = 0;
            if (auto out = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_OUT", {}); out.isNotEmpty())
            {
                juce::File file (out + "/phrase" + juce::String (++phraseNumber) + ".wav");
                file.deleteFile();
                juce::WavAudioFormat wav;
                if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (new juce::FileOutputStream (file), voiceSampleRate, 1, 24, {}, 0)))
                    writer->writeFromAudioSampleBuffer (rendered.audio, 0, rendered.audio.getNumSamples());
                std::cout << "  wrote " << file.getFullPathName() << " start " << rendered.start << "\n";
                for (size_t n = 0; n < phrase.size(); ++n)
                    std::cout << "    note " << (int) n << " " << phrase[n].start << ".." << phrase[n].end << "\n";
            }

            juce::String line;
            for (const auto& p : rendered.phonemes)
            {
                line << p.alias << " | ";
                used[p.alias]++;
            }

            std::cout << "PHRASE " << line << "\n  pitch missing or wrong in " << bad << " of " << inside
                      << " sung frames (" << juce::String (100.0 * bad / std::max (1, inside), 1) << "%)\n";

            // Where it goes wrong: runs of bad frames.
            juce::String runs;
            {
                const auto count = rendered.audio.getNumSamples();
                std::vector<double> x ((size_t) count);
                for (int i = 0; i < count; ++i)
                    x[(size_t) i] = rendered.audio.getSample (0, i);
                HarvestOption option;
                InitializeHarvestOption (&option);
                option.frame_period = framePeriodMs;
                option.f0_floor = 70;
                option.f0_ceil = 1000;
                const auto frames = GetSamplesForHarvest ((int) voiceSampleRate, count, framePeriodMs);
                std::vector<double> times ((size_t) frames), f0 ((size_t) frames);
                Harvest (x.data(), count, (int) voiceSampleRate, &option, times.data(), f0.data());

                for (size_t n = 0; n < phrase.size(); ++n)
                {
                    int in = 0, wrong = 0;
                    for (int k = 0; k < frames && k < (int) rendered.pitch.size(); ++k)
                    {
                        const auto t = rendered.start + k * framePeriodMs / 1000.0;
                        if (! (t > phrase[n].start + 0.06 && t < phrase[n].end - 0.06))
                            continue;
                        ++in;
                        const auto want = 440.0 * std::pow (2.0, (rendered.pitch[(size_t) k] - 69.0) / 12.0);
                        if (f0[(size_t) k] <= 0 || std::abs (12.0 * std::log2 (f0[(size_t) k] / want)) > 1.0)
                            ++wrong;
                    }
                    if (wrong > in / 10)
                        for (int k = 0; k < frames && k < (int) rendered.pitch.size(); k += 8)
                        {
                            const auto t = rendered.start + k * framePeriodMs / 1000.0;
                            if (t > phrase[n].start && t < phrase[n].end)
                                runs << "      t " << juce::String (t - phrase[n].start, 2) << " want " << juce::String (rendered.pitch[(size_t) k], 2)
                                     << " got " << juce::String (f0[(size_t) k] > 0 ? 69 + 12 * std::log2 (f0[(size_t) k] / 440) : 0.0, 2) << "\n";
                        }
                    if (wrong > 0)
                        runs << "    note " << (int) n << " '" << phrase[n].lyric << "': " << wrong << "/" << in << "\n";
                }
            }
            std::cout << runs;
        }
    }

    std::cout << "\nSOUNDS (after the consonant): frames, unvoiced, f0 jumps, >2 st from median, noise 0.5-4k\n";
    for (const auto& [alias, times] : used)
    {
        const auto* oto = bank->find (alias);
        if (oto == nullptr)
            continue;
        const auto s = cache.get (*oto);
        if (s == nullptr)
            continue;
        const auto st = statsFor (*oto, *s);
        std::cout << "  " << alias << "  " << st.frames << "  " << st.unvoiced << "  " << st.jumps << "  " << st.far
                  << "  " << juce::String (st.noise, 2) << "   median " << juce::String (s->medianF0, 0) << " Hz\n";
    }
}

} // namespace label::test

namespace label::test
{

TEST_CASE ("voice diagnosis: every sound in a real voicebank")
{
    const auto folder = juce::File (juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_ALL", {}));

    if (! folder.isDirectory())
        return;

    int sounds = 0, noisy = 0;
    juce::StringArray worst;

    for (const auto& oto : folder.findChildFiles (juce::File::findFiles, true, "oto.ini"))
    {
        juce::MemoryBlock data;
        oto.loadFileAsData (data);

        for (const auto& entry : vocal::parseOto (vocal::decodeVoicebankText (data.getData(), data.getSize()), oto.getParentDirectory()))
        {
            const auto s = vocal::AnalysisCache::analyse (entry);
            if (s == nullptr)
                continue;

            const auto st = statsFor (entry, *s);
            ++sounds;

            if (st.noise > 0.2)
            {
                ++noisy;
                worst.add (entry.alias + " " + juce::String (st.noise, 2));
            }
        }
    }

    std::cout << "ALL: " << sounds << " sounds, " << noisy << " sung as mostly noise (>0.2 after the consonant)\n  "
              << worst.joinIntoString (", ") << "\n";
}

// LABEL_DIAGNOSE_VOICE=<bank> LABEL_DIAGNOSE_SOUNDS="i り|a うぃ": frame by frame, each sound's
// pitch and noise (aperiodicity 500 Hz-4 kHz, 1 = all noise), to see where a sound turns hoarse.
TEST_CASE ("voice diagnosis: frames of chosen sounds")
{
    const auto folder = diagnoseFolder();
    const auto names = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_SOUNDS", {}), "|", {});

    if (! folder.isDirectory() || names.isEmpty())
        return;

    juce::String error;
    auto bank = Voicebank::load (folder, error);
    REQUIRE_MESSAGE (bank != nullptr, error);

    for (const auto& name : names)
    {
        const auto* oto = bank->find (name);
        const auto s = oto != nullptr ? AnalysisCache::analyse (*oto) : nullptr;

        if (s == nullptr)
        {
            std::cout << name << ": not in the bank\n";
            continue;
        }

        std::cout << name << "  overlap " << oto->overlap << "  preutterance " << oto->preutterance << "  consonant " << oto->consonant << "  lead-in ends " << s->leadInEndMs
                  << "\n  ms: Hz/noise\n";
        const auto hzPerBin = voiceSampleRate / s->fftSize;
        juce::String line;

        for (int i = 0; i < s->frames; ++i)
        {
            double sum = 0;
            int count = 0;
            for (int b = (int) (500 / hzPerBin); b < (int) (4000 / hzPerBin); ++b, ++count)
                sum += s->aperiodicity[(size_t) i * (size_t) s->bins + (size_t) b];

            line << juce::String (i * framePeriodMs, 0).paddedLeft (' ', 5) << ": " << juce::String (s->f0[(size_t) i], 0).paddedLeft (' ', 3)
                 << "/" << juce::String (sum / count, 2);

            if (i % 8 == 7 || i + 1 == s->frames)
            {
                std::cout << line << "\n";
                line.clear();
            }
        }
    }
}

} // namespace label::test
