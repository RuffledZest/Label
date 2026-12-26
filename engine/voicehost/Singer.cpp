#include "voicehost/Singer.h"

#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

namespace label::voicehost
{

namespace ds = vocal::diffsinger;
using onnx::Tensor;

namespace
{
    template <typename T>
    Tensor make (const std::string& name, Tensor::Type type, const std::vector<T>& values, std::vector<int64_t> shape)
    {
        Tensor t;
        t.name = name;
        t.type = type;
        t.shape = std::move (shape);
        t.data.replaceAll (values.data(), values.size() * sizeof (T));
        return t;
    }

    Tensor floats (const std::string& name, const std::vector<float>& v, std::vector<int64_t> shape)
    {
        return make (name, Tensor::Type::float32, v, std::move (shape));
    }

    Tensor ints (const std::string& name, const std::vector<int64_t>& v, std::vector<int64_t> shape)
    {
        return make (name, Tensor::Type::int64, v, std::move (shape));
    }

    Tensor bools (const std::string& name, const std::vector<bool>& v, std::vector<int64_t> shape)
    {
        std::vector<uint8_t> bytes (v.begin(), v.end()); // ONNX bools are one byte each
        return make (name, Tensor::Type::boolean, bytes, std::move (shape));
    }

    Tensor renamed (Tensor t, const std::string& name)
    {
        t.name = name;
        return t;
    }

    template <typename T>
    std::vector<T> valuesOf (const Tensor& t)
    {
        const auto* p = static_cast<const T*> (t.data.getData());
        return std::vector<T> (p, p + t.data.getSize() / sizeof (T));
    }

    int64_t n (size_t v)    { return (int64_t) v; }

    /** Runs a model with the inputs it asks for, out of everything on offer. */
    std::map<std::string, Tensor> call (onnx::Runtime& rt, const juce::File& model, const std::map<std::string, Tensor>& offered)
    {
        std::vector<Tensor> inputs;

        for (const auto& name : rt.inputNames (model))
        {
            const auto it = offered.find (name);

            if (it == offered.end())
                throw std::runtime_error ("The model " + model.getParentDirectory().getFileName().toStdString() + "/"
                                          + model.getFileName().toStdString() + " needs an input \"" + name
                                          + "\" that Label doesn't make yet.");

            inputs.push_back (it->second);
        }

        std::map<std::string, Tensor> out;
        for (auto& t : rt.run (model, inputs))
            out[t.name] = std::move (t);
        return out;
    }

    const Tensor& first (const std::map<std::string, Tensor>& outputs, const char* preferred)
    {
        if (const auto it = outputs.find (preferred); it != outputs.end())
            return it->second;

        if (outputs.empty())
            throw std::runtime_error ("A model gave no output.");

        return outputs.begin()->second;
    }

    /** The speaker's embedding (.emb: hidden_size floats) repeated `count` times: [1, count, hidden]. */
    Tensor embedding (const ds::ModelFolder& folder, const std::string& speaker, size_t count)
    {
        const auto hidden = (size_t) folder.config.hiddenSize;
        std::vector<float> one (hidden, 0.0f);

        if (! folder.speakers.empty())
        {
            const auto& file = folder.speakers[ds::speakerNamed (folder, speaker)].embedding;
            juce::MemoryBlock data;
            if (! file.loadFileAsData (data) || data.getSize() != hidden * sizeof (float))
                throw std::runtime_error ("The speaker file " + file.getFullPathName().toStdString() + " can't be read.");
            std::memcpy (one.data(), data.getData(), data.getSize());
        }

        std::vector<float> all;
        all.reserve (hidden * count);
        for (size_t i = 0; i < count; ++i)
            all.insert (all.end(), one.begin(), one.end());

        return floats ("spk_embed", all, { 1, n (count), n (hidden) });
    }

    /** Each phoneme's language id ("ja/a" -> languages["ja"]; silence and unknown -> 0). */
    std::vector<int64_t> languagesOf (const std::vector<std::string>& symbols, const ds::ModelFolder& folder)
    {
        std::vector<int64_t> ids;

        for (const auto& s : symbols)
        {
            const auto slash = s.find ('/');
            const auto lang = slash == std::string::npos ? std::string() : s.substr (0, slash);
            const auto it = folder.languages.find (lang);
            ids.push_back (it != folder.languages.end() ? it->second : 0);
        }

        return ids;
    }

    /** The diffusion settings a model takes: steps (and depth), or the older speedup form. */
    void sampling (std::map<std::string, Tensor>& in, const ds::Config& config, int steps, float depth)
    {
        steps = juce::jmax (1, steps);

        if (config.useContinuousAcceleration)
        {
            in["steps"] = ints ("steps", { steps }, { 1 });
            in["depth"] = floats ("depth", { depth }, { 1 });
            return;
        }

        // Older models: skip `speedup` of 1000 internal steps; with a depth, both whole numbers.
        auto depth1000 = (int64_t) std::lround (depth * 1000.0f);
        auto speedup = juce::jmax ((int64_t) 1, (config.useVariableDepth ? depth1000 : 1000) / steps);

        if (! config.useVariableDepth)
            while (1000 % speedup != 0 && speedup > 1)
                --speedup;

        depth1000 = depth1000 / speedup * speedup;
        in["speedup"] = ints ("speedup", { speedup }, { 1 });
        in["depth"] = ints ("depth", { depth1000 }, { 1 });
    }

    double seconds (double startMs)    { return (juce::Time::getMillisecondCounterHiRes() - startMs) / 1000.0; }
}

Singer::Singer (std::shared_ptr<const ds::Voice> v, ds::Vocoder voc, onnx::Runtime& rt)
    : voiceData (std::move (v)), vocoder (std::move (voc)), runtime (rt)
{
    if (const auto why = ds::mismatch (*voiceData, vocoder); ! why.empty())
        throw std::runtime_error (why);
}

Sung Singer::sing (const vocal::Phrase& notes, const vocal::Expression& expression, const Quality& quality, const std::string& speaker)
{
    if (notes.empty())
        throw std::runtime_error ("Nothing to sing.");

    const auto& voice = *voiceData;
    const auto& acoustic = voice.acoustic;
    const auto frame = acoustic.config.mel.frameSeconds();
    Sung out;
    auto clock = juce::Time::getMillisecondCounterHiRes();

    // 1. Phonemes, and how long each lasts.
    auto p = ds::phonemize (notes, voice.phonemizer().dictionary);
    out.unrecognised = p.unrecognised;
    out.seconds.phonemes = seconds (clock);
    clock = juce::Time::getMillisecondCounterHiRes();

    if (voice.duration)
    {
        const auto& f = *voice.duration;
        const auto durFrame = f.config.mel.frameSeconds();
        const auto in = ds::durationInputs (p, f.dictionary, durFrame);
        const auto count = n (in.tokens.size()), words = n (in.wordDiv.size());

        std::vector<std::string> symbols;
        for (const auto& phone : p.phones)
            symbols.push_back (phone.symbol);

        std::map<std::string, Tensor> offered {
            { "tokens", ints ("tokens", in.tokens, { 1, count }) },
            { "word_div", ints ("word_div", in.wordDiv, { 1, words }) },
            { "word_dur", ints ("word_dur", in.wordDur, { 1, words }) },
            { "languages", ints ("languages", languagesOf (symbols, f), { 1, count }) },
            { "ph_midi", ints ("ph_midi", in.phMidi, { 1, count }) },
            { "spk_embed", embedding (f, speaker, (size_t) count) },
        };

        for (auto& [name, t] : call (runtime, f.linguistic, offered))
            offered[name] = std::move (t);

        const auto lengths = valuesOf<float> (first (call (runtime, f.model, offered), "ph_dur_pred"));
        ds::fitTimings (p, std::vector<double> (lengths.begin(), lengths.end()), durFrame);
    }
    else
    {
        ds::fitTimings (p, ds::defaultLengths (p, frame), frame);
    }

    // Phonemes the user moved in the Vocal Editor's Sounds lane.
    ds::applyTimingEdits (p, notes, frame);

    out.seconds.duration = seconds (clock);
    clock = juce::Time::getMillisecondCounterHiRes();

    // 2. The frame grid, and the pitch line on it.
    const auto grid = ds::frameGrid (p, frame);
    const auto frames = grid.totalFrames, tokensCount = n (grid.symbols.size());
    std::vector<float> line;

    if (voice.pitch)
    {
        const auto& f = *voice.pitch;
        const auto words = ds::wordDivisions (grid, p);
        const auto noteIn = ds::noteInputs (notes, p, grid);
        const auto notesCount = n (noteIn.midi.size());

        std::map<std::string, Tensor> offered {
            { "tokens", ints ("tokens", ds::tokenize (grid.symbols, f.dictionary), { 1, tokensCount }) },
            { "ph_dur", ints ("ph_dur", grid.durations, { 1, tokensCount }) },
            { "word_div", ints ("word_div", words.div, { 1, n (words.div.size()) }) },
            { "word_dur", ints ("word_dur", words.dur, { 1, n (words.dur.size()) }) },
            { "languages", ints ("languages", languagesOf (grid.symbols, f), { 1, tokensCount }) },
        };

        for (auto& [name, t] : call (runtime, f.linguistic, offered))
            offered[name] = std::move (t);

        offered["note_midi"] = floats ("note_midi", noteIn.midi, { 1, notesCount });
        offered["note_dur"] = ints ("note_dur", noteIn.frames, { 1, notesCount });
        offered["note_rest"] = bools ("note_rest", noteIn.rest, { 1, notesCount });
        offered["pitch"] = floats ("pitch", std::vector<float> ((size_t) frames, 60.0f), { 1, frames });
        offered["retake"] = bools ("retake", std::vector<bool> ((size_t) frames, true), { 1, frames });
        // The track's Auto pitch is the pitch model's expressiveness: 100% (the default) and above
        // sing as the voice would, lower sings plainer.
        const auto expressiveness = juce::jlimit (0.0f, 1.0f, expression.strength);
        offered["expr"] = floats ("expr", std::vector<float> ((size_t) frames, expressiveness), { 1, frames });
        offered["spk_embed"] = embedding (f, speaker, (size_t) frames);
        sampling (offered, f.config, quality.pitchSteps, 1.0f);

        out.basePitch = valuesOf<float> (first (call (runtime, f.model, offered), "pitch_pred"));

        if ((int64_t) out.basePitch.size() != frames)
            throw std::runtime_error ("The pitch model gave " + std::to_string (out.basePitch.size()) + " frames for " + std::to_string (frames) + ".");

        const auto cents = ds::sample (expression[vocal::Param::pitch], grid);
        line = out.basePitch;
        for (size_t i = 0; i < line.size(); ++i)
            line[i] += cents[i] / 100.0f;
    }
    else
    {
        out.basePitch = ds::pitchLine (p, grid, {});
        line = ds::pitchLine (p, grid, expression);
    }

    out.seconds.pitch = seconds (clock);
    clock = juce::Time::getMillisecondCounterHiRes();

    // 3. The voice: a mel spectrogram.
    const auto f0 = ds::toHz (line);
    const auto& config = acoustic.config;

    std::map<std::string, Tensor> offered {
        { "tokens", ints ("tokens", ds::tokenize (grid.symbols, acoustic.dictionary), { 1, tokensCount }) },
        { "durations", ints ("durations", grid.durations, { 1, tokensCount }) },
        { "f0", floats ("f0", f0, { 1, frames }) },
        { "languages", ints ("languages", languagesOf (grid.symbols, acoustic), { 1, tokensCount }) },
        { "spk_embed", embedding (acoustic, speaker, (size_t) frames) },
        { "gender", floats ("gender", ds::keyShift (grid, expression, config.keyShiftLow, config.keyShiftHigh), { 1, frames }) },
        { "velocity", floats ("velocity", std::vector<float> ((size_t) frames, 1.0f), { 1, frames }) },
    };

    // 3a. Expression curves (energy, breathiness, voicing, tension), if the voice's acoustic model
    // takes any: the variance model predicts them from the pitch line, and Label's lanes are added.
    const auto needsVariance = config.useEnergyEmbed || config.useBreathinessEmbed || config.useVoicingEmbed || config.useTensionEmbed;

    if (needsVariance)
    {
        if (! voice.variance)
            throw std::runtime_error ("The voice's acoustic model needs expression curves but it has no variance model.");

        const auto& f = *voice.variance;

        if (std::abs (f.config.mel.frameSeconds() - frame) > 1e-9)
            throw std::runtime_error ("The voice's variance model uses another frame length than its acoustic model; Label can't use it yet.");

        const auto words = ds::wordDivisions (grid, p);
        std::map<std::string, Tensor> in {
            { "tokens", ints ("tokens", ds::tokenize (grid.symbols, f.dictionary), { 1, tokensCount }) },
            { "ph_dur", ints ("ph_dur", grid.durations, { 1, tokensCount }) },
            { "word_div", ints ("word_div", words.div, { 1, n (words.div.size()) }) },
            { "word_dur", ints ("word_dur", words.dur, { 1, n (words.dur.size()) }) },
            { "languages", ints ("languages", languagesOf (grid.symbols, f), { 1, tokensCount }) },
        };

        for (auto& [name, t] : call (runtime, f.linguistic, in))
            in[name] = std::move (t);

        const std::pair<bool, const char*> predicted[] { { f.config.predictEnergy, "energy" }, { f.config.predictBreathiness, "breathiness" },
                                                         { f.config.predictVoicing, "voicing" }, { f.config.predictTension, "tension" } };
        int64_t count = 0;

        for (const auto& [on, name] : predicted)
        {
            if (on)
            {
                in[name] = floats (name, std::vector<float> ((size_t) frames, 0.0f), { 1, frames });
                ++count;
            }
        }

        in["pitch"] = floats ("pitch", line, { 1, frames });
        in["retake"] = bools ("retake", std::vector<bool> ((size_t) (frames * count), true), { 1, frames, count });
        in["spk_embed"] = embedding (f, speaker, (size_t) frames);
        sampling (in, f.config, quality.pitchSteps, 1.0f);

        const auto outputs = call (runtime, f.model, in);
        const auto curve = [&] (const char* name)
        {
            const auto it = outputs.find (std::string (name) + "_pred");
            return it != outputs.end() ? valuesOf<float> (it->second) : std::vector<float> {};
        };

        ds::Variance v { curve ("energy"), curve ("breathiness"), curve ("voicing"), curve ("tension") };
        ds::applyUserOffsets (v, grid, expression);

        const std::pair<bool, std::pair<const char*, std::vector<float>*>> used[] {
            { config.useEnergyEmbed, { "energy", &v.energy } }, { config.useBreathinessEmbed, { "breathiness", &v.breathiness } },
            { config.useVoicingEmbed, { "voicing", &v.voicing } }, { config.useTensionEmbed, { "tension", &v.tension } } };

        for (const auto& [on, what] : used)
        {
            if (! on)
                continue;

            if ((int64_t) what.second->size() != frames)
                throw std::runtime_error (std::string ("The voice's variance model didn't predict the ") + what.first + " curve its acoustic model needs.");

            offered[what.first] = floats (what.first, *what.second, { 1, frames });
        }
    }

    const auto maxDepth = (float) (config.useContinuousAcceleration ? config.maxDepth : config.maxDepth / 1000.0);
    const auto depth = quality.depth < 0 ? maxDepth : juce::jmin (quality.depth, maxDepth > 0 ? maxDepth : 1.0f);
    sampling (offered, config, quality.acousticSteps, depth);

    auto mel = first (call (runtime, acoustic.model, offered), "mel");
    out.seconds.acoustic = seconds (clock);
    clock = juce::Time::getMillisecondCounterHiRes();

    // 4. Audio. Mel values are converted when the voice and the vocoder use different log bases.
    if (vocoder.mel.base != config.mel.base)
    {
        const auto k = vocoder.mel.base == "e" ? 2.30259f : 0.434294f;
        auto* m = static_cast<float*> (mel.data.getData());
        for (size_t i = 0; i < mel.data.getSize() / sizeof (float); ++i)
            m[i] *= k;
    }

    const auto wave = first (call (runtime, vocoder.model, { { "mel", renamed (mel, "mel") }, { "f0", floats ("f0", f0, { 1, frames }) } }), "waveform");
    out.audio = valuesOf<float> (wave);
    out.sampleRate = vocoder.mel.sampleRate;
    out.seconds.vocoder = seconds (clock);

    // The Volume lane: through the energy curve when the voice has one (above), else as plain gain,
    // interpolated per frame so it moves smoothly.
    if (! config.useEnergyEmbed && ! expression[vocal::Param::volume].isEmpty())
    {
        const auto& volume = expression[vocal::Param::volume];
        const auto gainOf = [] (float db) { return db <= -96.0f ? 0.0f : std::pow (10.0f, db / 20.0f); };
        const auto samplesPerFrame = juce::jmax (1, (int) std::lround (out.sampleRate * frame));

        for (size_t i = 0; i < out.audio.size(); i += (size_t) samplesPerFrame)
        {
            const auto t0 = grid.start + (double) i / out.sampleRate;
            const auto g0 = gainOf (volume.valueAt (t0));
            const auto g1 = gainOf (volume.valueAt (t0 + frame));
            const auto end = juce::jmin (out.audio.size(), i + (size_t) samplesPerFrame);

            for (auto j = i; j < end; ++j)
                out.audio[j] *= g0 + (g1 - g0) * (float) (j - i) / (float) samplesPerFrame;
        }
    }

    out.start = grid.start;
    out.frameSeconds = frame;
    out.pitch = std::move (line);

    // Which note each phoneme is shown under: a consonant belongs to the vowel after it (the "k" of
    // く is shown on く, though DiffSinger times it at the end of the note before).
    const auto shown = ds::shownOn (p);

    for (size_t i = 1; i < p.phones.size(); ++i)
    {
        const auto& phone = p.phones[i];
        const auto word = phone.word >= 0 && (size_t) phone.word < p.wordNotes.size() ? p.wordNotes[(size_t) phone.word] : 0;
        out.phones.push_back ({ phone.symbol, phone.start, phone.end, juce::jmax (0, shown[i]), word });
    }

    return out;
}

} // namespace label::voicehost
