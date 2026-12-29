#include "vocal/core/PhraseSinger.h"
#include "vocal/core/VocalRenderer.h"
#include "vocal/english/Arpasing.h"
#include "voicehost/Protocol.h"

#include <cmath>
#include <mutex>

namespace label::vocal
{

namespace
{
    class UtauSinger final : public PhraseSinger
    {
    public:
        UtauSinger (std::shared_ptr<const Voicebank> b, AnalysisCache& a) : bank (std::move (b)), analysis (a) {}

        juce::String identity() const override    { return bank->getFolder().getFullPathName(); }

        RenderedPhrase sing (const Phrase& phrase, const Expression& expression, RenderQuality, juce::StringArray& missing,
                             juce::String&, const std::atomic<bool>* cancel) const override
        {
            return renderPhrase (*bank, phrase, expression, analysis, missing, cancel);
        }

    private:
        std::shared_ptr<const Voicebank> bank;
        AnalysisCache& analysis;
    };

    /** The files a voice or a vocoder sings with (not its samples and pictures): name, size and date. */
    juce::String filesIn (const juce::File& shared)
    {
        // A copy of its own: other threads read the shared one (see privateCopy in utau/Synthesizer.cpp).
        const juce::File folder (juce::String::fromUTF8 (shared.getFullPathName().toRawUTF8()));
        juce::StringArray list;

        for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles))
        {
            const auto file = entry.getFile();
            if (! file.hasFileExtension ("wav;flac;mp3;ogg;png;jpg;jpeg;bmp;gif;webp"))
                list.add (file.getRelativePathFrom (folder) + ":" + juce::String (entry.getFileSize()) + ":" + juce::String (entry.getModificationTime().toMilliseconds()));
        }

        list.sort (false);
        return list.joinIntoString ("|") + "\n";
    }

    /** Asks the voice helper to sing, and turns its answer into what the render cache keeps. */
    class DiffSingerSinger final : public PhraseSinger
    {
    public:
        DiffSingerSinger (VocalEngine& e, DiffSingerSettings s) : engine (e), settings (std::move (s)) {}

        juce::String identity() const override
        {
            return "diffsinger:" + settings.voice.getFullPathName() + "|" + settings.language + "|" + settings.vocoders.getFullPathName()
                 + (settings.speaker.isNotEmpty() ? "|" + settings.speaker : juce::String());
        }

        bool singsQuickly() const override    { return false; }

        juce::String madeFrom() const override
        {
            // Once for a singer (each change to the song makes new ones), by whichever phrase asks first.
            std::call_once (listed, [this]
            {
                files = filesIn (settings.voice);
                if (settings.vocoder != juce::File() && ! settings.vocoder.isAChildOf (settings.voice))
                    files << filesIn (settings.vocoder);
            });
            return files;
        }

        RenderedPhrase sing (const Phrase& phrase, const Expression& expression, RenderQuality quality, juce::StringArray& missing,
                             juce::String& error, const std::atomic<bool>* cancel) const override
        {
            namespace ids = voicehost::ids;
            juce::ValueTree request (ids::request);
            request.setProperty (ids::type, ids::sing.toString(), nullptr);
            request.setProperty (ids::voice, settings.voice.getFullPathName(), nullptr);
            request.setProperty (ids::language, settings.language, nullptr);
            if (settings.speaker.isNotEmpty())
                request.setProperty (ids::speaker, settings.speaker, nullptr);
            request.setProperty (ids::vocoders, settings.vocoders.getFullPathName(), nullptr);
            request.setProperty (ids::acousticSteps, diffSingerSteps (quality, true), nullptr);
            request.setProperty (ids::pitchSteps, diffSingerSteps (quality, false), nullptr);
            request.setProperty (ids::strength, expression.strength, nullptr);

            for (const auto& n : phrase)
            {
                juce::ValueTree note (ids::note);
                note.setProperty (ids::start, n.start, nullptr);
                note.setProperty (ids::end, n.end, nullptr);
                note.setProperty (ids::pitch, n.pitch, nullptr);
                note.setProperty (ids::lyric, n.lyric, nullptr);

                if (! n.sounds.empty())
                {
                    juce::DynamicObject written;
                    writeSoundEdits ({ n.lyric, n.sounds }, written);
                    if (written.hasProperty ("sounds"))
                        note.setProperty (ids::sounds, juce::JSON::toString (written.getProperty ("sounds"), true), nullptr);
                }

                request.appendChild (note, nullptr);
            }

            const std::pair<Param, const char*> lanes[] { { Param::pitch, "pitch" }, { Param::volume, "volume" }, { Param::gender, "gender" },
                                                          { Param::tension, "tension" }, { Param::breath, "breath" } };

            for (const auto& [param, name] : lanes)
            {
                const auto& points = expression[param].points;

                if (points.empty())
                    continue;

                std::vector<double> data;
                for (const auto& [t, v] : points)
                {
                    data.push_back (t);
                    data.push_back ((double) v);
                }

                juce::ValueTree curve (ids::curve);
                curve.setProperty (ids::param, name, nullptr);
                curve.setProperty (ids::data, juce::MemoryBlock (data.data(), data.size() * sizeof (double)), nullptr);
                request.appendChild (curve, nullptr);
            }

            // A phrase can take a while on the CPU (and longer on the first, while the models load).
            // In turn: phrases replaced while they wait are never sent to the helper. An audition
            // doesn't queue behind them: it goes straight to the helper, which takes it after the
            // phrase it is singing.
            const auto result = quality == RenderQuality::audition ? engine.getVoiceHost().request (request, 300000)
                                                                   : engine.getVoiceHost().requestInTurn (request, 300000, cancel);
            RenderedPhrase out;

            if (cancel != nullptr && cancel->load())
                return out;

            if (! result.ok())
            {
                error = result.error;
                return out;
            }

            const auto& reply = result.reply;
            const auto* audio = reply[ids::audio].getBinaryData();
            const auto rate = (double) reply[ids::sampleRate];

            if (audio == nullptr || rate <= 0)
            {
                error = "The voice helper sent no audio.";
                return out;
            }

            const auto* samples = static_cast<const float*> (audio->getData());
            const auto count = (int) (audio->getSize() / sizeof (float));
            out.start = (double) reply[ids::start];

            if (std::abs (rate - voiceSampleRate) < 0.5)
            {
                out.audio.setSize (1, count);
                out.audio.copyFrom (0, 0, samples, count);
            }
            else
            {
                // A vocoder at another rate: to Label's voice rate.
                const auto ratio = rate / voiceSampleRate;
                const auto outCount = (int) std::floor (count / ratio);
                out.audio.setSize (1, juce::jmax (0, outCount));
                juce::LagrangeInterpolator resampler;
                resampler.process (ratio, samples, out.audio.getWritePointer (0), outCount, count, 0);
            }

            const auto length = out.audio.getNumSamples() / voiceSampleRate;
            const auto frameSeconds = (double) reply[ids::frameSeconds];
            const auto floats = [&] (const juce::Identifier& id)
            {
                std::vector<float> v;
                if (const auto* d = reply[id].getBinaryData())
                    v.assign (static_cast<const float*> (d->getData()), static_cast<const float*> (d->getData()) + d->getSize() / sizeof (float));
                return v;
            };

            out.pitch = toLabelFrames (floats (ids::pitch), frameSeconds, length);
            out.basePitch = toLabelFrames (floats (ids::basePitch), frameSeconds, length);

            // Each phoneme (language prefix dropped), under the note it's shown with, in time order.
            for (const auto& child : reply)
            {
                if (child.hasType (ids::phone))
                {
                    const auto note = (int) child[ids::note];

                    if (note < 0 || note >= (int) phrase.size())
                        continue;

                    const auto word = (int) child.getProperty (ids::word, note);
                    out.phonemes.push_back ({ (size_t) note, child[ids::symbol].toString().fromLastOccurrenceOf ("/", false, false),
                                              (double) child[ids::start], 0.0, juce::jlimit (0, (int) phrase.size() - 1, word) });
                }
                else if (child.hasType (ids::unrecognised))
                {
                    const auto note = (int) child[ids::note];
                    missing.addIfNotAlreadyThere (note >= 0 && note < (int) phrase.size() ? phrase[(size_t) note].lyric : child[ids::text].toString());
                }
            }

            std::stable_sort (out.phonemes.begin(), out.phonemes.end(), [] (const auto& a, const auto& b) { return a.begin < b.begin; });

            return out;
        }

    private:
        VocalEngine& engine;
        DiffSingerSettings settings;
        mutable std::once_flag listed;
        mutable juce::String files;
    };
}

std::shared_ptr<const PhraseSinger> singUtau (std::shared_ptr<const Voicebank> bank, AnalysisCache& analysis)
{
    return bank != nullptr ? std::make_shared<const UtauSinger> (std::move (bank), analysis) : nullptr;
}

std::shared_ptr<const PhraseSinger> singDiffSinger (VocalEngine& engine, DiffSingerSettings settings)
{
    return std::make_shared<const DiffSingerSinger> (engine, std::move (settings));
}

std::shared_ptr<const PhraseSinger> singerFor (VocalEngine& engine, const juce::File& folder, const juce::String& language,
                                               std::vector<VocalNote>& notes, juce::String& error, const juce::String& speaker)
{
    if (engine.isDiffSinger (folder))
    {
        auto voice = engine.getDiffSingerVoice (folder, language, error);

        if (voice == nullptr)
            return nullptr;

        try
        {
            const auto vocoders = engine.getVocodersFolder();
            const auto vocoder = diffsinger::findVocoder (*voice, vocoders);

            if (const auto why = diffsinger::mismatch (*voice, vocoder); ! why.empty())
            {
                error = juce::String::fromUTF8 (why.c_str());
                return nullptr;
            }

            return singDiffSinger (engine, { folder, language, vocoders, speaker, vocoder.folder });
        }
        catch (const std::exception& e)
        {
            error = juce::String::fromUTF8 (e.what());
            return nullptr;
        }
    }

    auto bank = engine.getVoicebank (folder, error);

    if (bank == nullptr)
        return nullptr;

    if (language == "en")
        notes = english::forBank (std::move (notes), *bank);

    return singUtau (std::move (bank), engine.getAnalysis());
}

Phrase auditionPhrase (int pitch, const juce::String& lyric, double seconds)
{
    constexpr double lead = 0.5;
    return { VocalNote { lead, lead + juce::jlimit (0.1, 2.0, seconds), juce::jlimit (0, 127, pitch), lyric, 1.0f } };
}

std::vector<float> toLabelFrames (const std::vector<float>& line, double fromSeconds, double lengthSeconds)
{
    std::vector<float> out;

    if (line.empty() || fromSeconds <= 0)
        return out;

    const auto step = framePeriodMs / 1000.0;
    const auto frames = (size_t) std::floor (lengthSeconds / step);
    out.reserve (frames);

    for (size_t k = 0; k < frames; ++k)
    {
        const auto x = (double) k * step / fromSeconds;
        const auto i = (size_t) std::floor (x);

        if (i + 1 >= line.size())
            out.push_back (line.back());
        else
            out.push_back (line[i] + (line[i + 1] - line[i]) * (float) (x - (double) i));
    }

    return out;
}

} // namespace label::vocal
