#include "vocal/diffsinger/Voice.h"
#include "vocal/diffsinger/Yaml.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace label::vocal::diffsinger
{

namespace
{
    // Largest files read, checked before reading: settings are small, a dictionary of a whole
    // language (CMU-sized) is a few MB.
    constexpr juce::int64 maxSettingsBytes = 1 << 20;
    constexpr juce::int64 maxListBytes = 4 << 20;
    constexpr juce::int64 maxDictionaryBytes = 64 << 20;
    constexpr size_t maxPhonemes = 65536;

    [[noreturn]] void fail (const juce::String& message)
    {
        throw VoiceError (message.toStdString());
    }

    juce::String inQuotes (const std::string& s)    { return "\"" + juce::String::fromUTF8 (s.c_str()) + "\""; }

    /** A file named by the voice, relative to `folder` and inside `root` (the voice's folder; by
        default `folder` itself): no absolute paths, no links. A model folder inside the voice
        (dsdur, dspitch, dsvariance) may name files in the folders beside it ("../files/dur.onnx",
        as CHiAKi's do), so ".." is allowed there, as long as the file stays inside the voice. */
    juce::File inside (const juce::File& folder, const std::string& name, const juce::String& what, const juce::File& root = {})
    {
        const auto top = root == juce::File() ? folder : root;
        const auto relative = juce::String::fromUTF8 (name.c_str()).replaceCharacter ('\\', '/');

        if (relative.isEmpty())
            fail (what + " has no file name");

        if (juce::File::isAbsolutePath (relative) || relative.startsWithChar ('/') || relative.containsChar (':'))
            fail (what + " names " + inQuotes (name) + ", which is outside its own folder");

        if (top == folder)
            for (const auto& part : juce::StringArray::fromTokens (relative, "/", ""))
                if (part == "..")
                    fail (what + " names " + inQuotes (name) + ", which is outside its own folder");

        const auto file = folder.getChildFile (relative);

        if (! file.isAChildOf (top))
            fail (what + " names " + inQuotes (name) + ", which is outside its own folder");

        for (auto f = file; f != top && f.isAChildOf (top); f = f.getParentDirectory())
            if (f.isSymbolicLink())
                fail (what + " " + inQuotes (name) + " is a link; Label only reads files inside the folder they came in");

        return file;
    }

    juce::File existing (const juce::File& folder, const std::string& name, const juce::String& what, const juce::File& root = {})
    {
        const auto file = inside (folder, name, what, root);

        if (! file.existsAsFile())
            fail (what + " " + inQuotes (name) + " is missing from " + folder.getFullPathName());

        return file;
    }

    std::string readText (const juce::File& file, juce::int64 maxBytes)
    {
        if (! file.existsAsFile())
            fail (file.getFullPathName() + " is missing");

        if (file.getSize() > maxBytes)
            fail (file.getFileName() + " is " + juce::File::descriptionOfSizeInBytes (file.getSize())
                  + ", more than a voice's " + file.getFileName() + " should be");

        juce::MemoryBlock data;

        if (! file.loadFileAsData (data))
            fail ("Label couldn't read " + file.getFullPathName());

        return std::string (static_cast<const char*> (data.getData()), data.getSize()); // bytes as they are: UTF-8
    }

    yaml::Node readYaml (const juce::File& file, juce::int64 maxBytes)
    {
        try
        {
            return yaml::parse (readText (file, maxBytes), file.getFileName().toStdString());
        }
        catch (const yaml::Error& e)
        {
            fail (juce::String::fromUTF8 (e.what()) + " (" + file.getFullPathName() + ")");
        }
    }

    template <typename T>
    T inRange (std::optional<long long> value, T fallback, long long low, long long high, const char* key)
    {
        if (! value)
            return fallback;

        if (*value < low || *value > high)
            fail (juce::String (key) + " is " + juce::String (*value) + "; it should be from "
                  + juce::String (low) + " to " + juce::String (high));

        return (T) *value;
    }

    double toNumber (const std::string& text, const char* what)
    {
        char* end = nullptr;
        const auto value = std::strtod (text.c_str(), &end);

        if (text.empty() || end != text.c_str() + text.size() || ! std::isfinite (value))
            fail (juce::String (what) + " should be numbers, not " + inQuotes (text));

        return value;
    }

    MelSettings readMel (const yaml::Node& n)
    {
        MelSettings m;
        m.sampleRate = inRange (n.integer ("sample_rate"), m.sampleRate, 8000, 384000, "sample_rate");
        m.hopSize = inRange (n.integer ("hop_size"), m.hopSize, 1, 16384, "hop_size");
        m.winSize = inRange (n.integer ("win_size"), m.winSize, 1, 65536, "win_size");
        m.fftSize = inRange (n.integer ("fft_size"), m.fftSize, 1, 65536, "fft_size");
        m.melBins = inRange (n.integer ("num_mel_bins"), m.melBins, 1, 255, "num_mel_bins");
        m.fmin = n.number ("mel_fmin").value_or (m.fmin);
        m.fmax = n.number ("mel_fmax").value_or (m.fmax);
        m.base = n.text ("mel_base").value_or (m.base);
        m.scale = n.text ("mel_scale").value_or (m.scale);

        if (m.fmin < 0 || m.fmax <= m.fmin || m.fmax > m.sampleRate)
            fail ("mel_fmin and mel_fmax should be 0 <= mel_fmin < mel_fmax <= sample_rate");

        if (m.base != "10" && m.base != "e")
            fail ("mel_base is " + inQuotes (m.base) + "; it should be 10 or e");

        if (m.scale != "slaney" && m.scale != "htk")
            fail ("mel_scale is " + inQuotes (m.scale) + "; it should be slaney or htk");

        return m;
    }

    Config parseConfig (const yaml::Node& n)
    {
        if (! n.isMap() && ! n.isNull()) // an empty file means "all defaults"
            fail ("dsconfig.yaml should be a list of settings");

        Config c;
        c.phonemes = n.text ("phonemes").value_or (c.phonemes);
        c.languages = n.text ("languages").value_or ("");
        c.acoustic = n.text ("acoustic").value_or ("");
        c.vocoder = n.text ("vocoder").value_or ("");
        c.dur = n.text ("dur").value_or ("");
        c.durType = n.text ("dur_type").value_or ("");
        c.linguistic = n.text ("linguistic").value_or ("");
        c.pitch = n.text ("pitch").value_or ("");
        c.variance = n.text ("variance").value_or ("");
        c.speakers = n.texts ("speakers").value_or (std::vector<std::string> {});
        c.hiddenSize = inRange (n.integer ("hidden_size"), c.hiddenSize, 1, 8192, "hidden_size");

        c.useKeyShiftEmbed = n.boolean ("use_key_shift_embed").value_or (false);
        c.useSpeedEmbed = n.boolean ("use_speed_embed").value_or (false);
        c.useEnergyEmbed = n.boolean ("use_energy_embed").value_or (false);
        c.useBreathinessEmbed = n.boolean ("use_breathiness_embed").value_or (false);
        c.useVoicingEmbed = n.boolean ("use_voicing_embed").value_or (false);
        c.useTensionEmbed = n.boolean ("use_tension_embed").value_or (false);

        if (const auto* aug = n.find ("augmentation_args"))
        {
            if (const auto* shifting = aug->find ("random_pitch_shifting"))
            {
                if (const auto range = shifting->texts ("range"))
                {
                    if (range->size() != 2)
                        fail ("random_pitch_shifting's range should be two numbers, [lowest, highest]");

                    c.keyShiftLow = (float) toNumber ((*range)[0], "random_pitch_shifting's range");
                    c.keyShiftHigh = (float) toNumber ((*range)[1], "random_pitch_shifting's range");

                    if (c.keyShiftLow > 0 || c.keyShiftHigh < 0 || c.keyShiftHigh - c.keyShiftLow > 48)
                        fail ("random_pitch_shifting's range should run from 0 or below to 0 or above, in semitones");
                }
            }
        }

        c.useContinuousAcceleration = n.boolean ("use_continuous_acceleration").value_or (false);
        c.useVariableDepth = n.boolean ("use_variable_depth").value_or (n.boolean ("use_shallow_diffusion").value_or (false));
        c.useLangId = n.boolean ("use_lang_id").value_or (false);
        c.maxDepth = n.number ("max_depth").value_or (0.0);

        if (c.maxDepth < 0 || c.maxDepth > (c.useContinuousAcceleration ? 1.0 : 1000.0))
            fail ("max_depth is out of range");

        c.predictDur = n.boolean ("predict_dur").value_or (true);
        c.predictEnergy = n.boolean ("predict_energy").value_or (true);
        c.predictBreathiness = n.boolean ("predict_breathiness").value_or (true);
        c.predictVoicing = n.boolean ("predict_voicing").value_or (false);
        c.predictTension = n.boolean ("predict_tension").value_or (false);
        c.useExpr = n.boolean ("use_expr").value_or (false);
        c.useNoteRest = n.boolean ("use_note_rest").value_or (false);

        if (! c.durType.empty() && c.durType != "abs" && c.durType != "rel")
            fail ("dur_type is " + inQuotes (c.durType) + "; it should be abs or rel");

        c.mel = readMel (n);
        return c;
    }

    /** phonemes.txt (one per line, line number = id) or a .json map of phoneme -> id. */
    std::map<std::string, int64_t> readTokens (const juce::File& file)
    {
        const auto text = juce::String::fromUTF8 (readText (file, maxListBytes).c_str());
        std::map<std::string, int64_t> tokens;

        if (file.hasFileExtension ("json"))
        {
            const auto json = juce::JSON::parse (text);

            if (auto* object = json.getDynamicObject())
            {
                for (const auto& [name, id] : object->getProperties())
                {
                    if (! (id.isInt() || id.isInt64()) || (juce::int64) id < 0 || (juce::int64) id >= (juce::int64) maxPhonemes)
                        fail (file.getFileName() + ": " + name.toString() + " has no valid number");

                    tokens[name.toString().toStdString()] = (int64_t) (juce::int64) id;
                }
            }
            else
            {
                fail (file.getFileName() + " should map each phoneme to its number");
            }
        }
        else
        {
            juce::StringArray lines;
            lines.addLines (text);

            // A final line break leaves an empty last line; it isn't a phoneme.
            while (! lines.isEmpty() && lines[lines.size() - 1].isEmpty())
                lines.remove (lines.size() - 1);

            for (int i = 0; i < lines.size(); ++i)
                tokens[lines[i].toStdString()] = i;
        }

        if (tokens.empty())
            fail (file.getFileName() + " lists no phonemes");

        if (tokens.size() > maxPhonemes)
            fail (file.getFileName() + " lists more than " + juce::String ((int) maxPhonemes) + " phonemes");

        return tokens;
    }

    /** dsdict.yaml: "symbols" (each with its type) and "entries" (grapheme -> phonemes). */
    void readDictionary (const juce::File& file, Dictionary& d)
    {
        const auto root = readYaml (file, maxDictionaryBytes);
        const auto name = file.getFileName();

        if (const auto* symbols = root.find ("symbols"))
        {
            if (! symbols->isSequence())
                fail (name + ": \"symbols\" should be a list");

            for (const auto& s : symbols->items)
            {
                const auto symbol = s.text ("symbol");
                const auto type = s.text ("type").value_or ("");

                if (! symbol)
                    fail (name + ": a symbol has no name");

                d.symbols[*symbol] = type == "vowel" ? SymbolKind::vowel
                                   : (type == "semivowel" || type == "liquid") ? SymbolKind::glide
                                                                               : SymbolKind::consonant;
            }
        }

        if (const auto* entries = root.find ("entries"))
        {
            if (! entries->isSequence())
                fail (name + ": \"entries\" should be a list");

            for (const auto& e : entries->items)
            {
                const auto grapheme = e.text ("grapheme");
                const auto phonemes = e.texts ("phonemes");

                if (! grapheme || ! phonemes)
                    continue;

                // As OpenUtau does: phonemes the dictionary doesn't declare are dropped.
                std::vector<std::string> known;

                for (const auto& p : *phonemes)
                    if (d.symbols.count (p) > 0 || p == silence || p == breath)
                        known.push_back (p);

                d.words[*grapheme] = std::move (known);
            }
        }
    }

    /** The dictionary file a folder has for `language`, if any. */
    std::optional<juce::File> dictionaryIn (const juce::File& folder, const std::string& language)
    {
        if (! language.empty())
            if (const auto f = folder.getChildFile ("dsdict-" + juce::String (language) + ".yaml"); f.existsAsFile())
                return f;

        if (const auto f = folder.getChildFile ("dsdict.yaml"); f.existsAsFile())
            return f;

        return std::nullopt;
    }

    ModelFolder loadFolder (const juce::File& path, const std::string& language, const juce::File& root = {})
    {
        ModelFolder m;
        m.path = path;

        try
        {
            m.config = parseConfig (readYaml (path.getChildFile ("dsconfig.yaml"), maxSettingsBytes));
        }
        catch (const VoiceError& e)
        {
            fail (juce::String::fromUTF8 (e.what()) + " (" + path.getChildFile ("dsconfig.yaml").getFullPathName() + ")");
        }
        catch (const yaml::Error& e)
        {
            fail (juce::String::fromUTF8 (e.what()) + " (" + path.getChildFile ("dsconfig.yaml").getFullPathName() + ")");
        }

        m.dictionary.tokens = readTokens (existing (path, m.config.phonemes, "The phoneme list", root));

        if (const auto dict = dictionaryIn (path, language))
            readDictionary (*dict, m.dictionary);

        m.dictionary.lyricsLanguage = language;

        if (m.config.useLangId)
        {
            if (m.config.languages.empty())
                fail ("dsconfig.yaml says the voice has several languages (use_lang_id) but names no languages file ("
                      + path.getFullPathName() + ")");

            const auto file = existing (path, m.config.languages, "The languages file", root);
            const auto json = juce::JSON::parse (juce::String::fromUTF8 (readText (file, maxSettingsBytes).c_str()));

            if (auto* object = json.getDynamicObject())
                for (const auto& [name, id] : object->getProperties())
                    if (id.isInt() || id.isInt64())
                        m.languages[name.toString().toStdString()] = (int64_t) (juce::int64) id;

            if (m.languages.empty())
                fail (file.getFileName() + " lists no languages");

            m.dictionary.language = language;
        }

        for (const auto& speaker : m.config.speakers)
        {
            const auto file = existing (path, speaker + ".emb", "The speaker", root);
            const auto expected = (juce::int64) m.config.hiddenSize * 4;

            if (file.getSize() != expected)
                fail ("The speaker " + inQuotes (speaker) + " is " + juce::String (file.getSize()) + " bytes; "
                      + juce::String (m.config.hiddenSize) + " numbers (hidden_size) are " + juce::String (expected));

            m.speakers.push_back ({ speaker, file });
        }

        return m;
    }

    /** A predictor folder: its dsconfig.yaml, linguistic encoder and model. Its dictionary falls
        back to the voice's own (only the phoneme numbers are always its own). */
    std::optional<ModelFolder> loadPredictor (const juce::File& voiceFolder, const char* name,
                                              std::string Config::* model, const ModelFolder& acoustic,
                                              const std::string& language)
    {
        const auto path = voiceFolder.getChildFile (name);

        if (! path.getChildFile ("dsconfig.yaml").existsAsFile())
            return std::nullopt;

        if (path.isSymbolicLink())
            fail (juce::String (name) + " is a link; Label only reads files inside the folder they came in");

        auto m = loadFolder (path, language, voiceFolder);
        const auto what = juce::String ("The ") + name + " folder's";
        m.linguistic = existing (path, m.config.linguistic, what + " linguistic encoder", voiceFolder);
        m.model = existing (path, m.config.*model, what + " model", voiceFolder);

        if (m.dictionary.symbols.empty())
        {
            m.dictionary.symbols = acoustic.dictionary.symbols;
            m.dictionary.words = acoustic.dictionary.words;
        }

        return m;
    }
}

Config readConfig (const std::string& yamlText)
{
    try
    {
        return parseConfig (yaml::parse (yamlText, "dsconfig.yaml"));
    }
    catch (const yaml::Error& e)
    {
        throw VoiceError (e.what());
    }
}

namespace
{
    std::vector<std::string> languagesIn (const ModelFolder& phonemizer)
    {
        std::vector<std::string> codes;

        for (const auto& [code, id] : phonemizer.languages)
            codes.push_back (code);

        if (codes.empty())
            for (const auto& file : phonemizer.path.findChildFiles (juce::File::findFiles, false, "dsdict-*.yaml"))
                codes.push_back (file.getFileNameWithoutExtension().fromFirstOccurrenceOf ("-", false, false).toStdString());

        std::sort (codes.begin(), codes.end());
        return codes;
    }
}

namespace
{
    std::string fileOf (const std::string& speaker)
    {
        const auto slash = speaker.find_last_of ("/\\");
        return slash == std::string::npos ? speaker : speaker.substr (slash + 1);
    }
}

size_t speakerNamed (const ModelFolder& folder, const std::string& name)
{
    for (size_t i = 0; i < folder.speakers.size(); ++i)
        if (folder.speakers[i].name == name)
            return i;

    for (size_t i = 0; i < folder.speakers.size(); ++i)
        if (! name.empty() && fileOf (folder.speakers[i].name) == fileOf (name))
            return i;

    return 0;
}

std::vector<Colour> coloursOf (const Voice& voice)
{
    std::vector<Colour> colours;

    if (voice.acoustic.speakers.size() < 2)
        return colours;

    for (const auto& speaker : voice.acoustic.speakers)
    {
        Colour colour { speaker.name, fileOf (speaker.name) };

        for (const auto& bank : voice.subbanks)
            if (! bank.color.empty() && (bank.suffix == speaker.name || bank.suffix == fileOf (speaker.name)))
            {
                colour.name = bank.color;
                break;
            }

        colours.push_back (std::move (colour));
    }

    return colours;
}

bool isDiffSingerVoice (const juce::File& folder)
{
    if (! folder.isDirectory())
        return false;

    if (const auto character = folder.getChildFile ("character.yaml"); character.existsAsFile() && character.getSize() <= maxSettingsBytes)
    {
        try
        {
            if (const auto type = readYaml (character, maxSettingsBytes).text ("singer_type"))
                return juce::String (*type).equalsIgnoreCase ("diffsinger");
        }
        catch (const std::exception&)
        {
            // An unreadable character.yaml says nothing: fall back to the older check.
        }
    }

    return folder.getChildFile ("dsconfig.yaml").existsAsFile();
}

Voice loadVoice (const juce::File& folder, const std::string& language)
{
    if (! folder.isDirectory())
        fail (folder.getFullPathName() + " isn't a folder");

    Voice v;
    v.folder = folder;
    v.name = folder.getFileName().toStdString();

    if (const auto character = folder.getChildFile ("character.yaml"); character.existsAsFile())
    {
        const auto c = readYaml (character, maxSettingsBytes);

        try
        {
            v.name = c.text ("name").value_or (v.name);
            v.author = c.text ("author").value_or ("");
            v.web = c.text ("web").value_or ("");

            if (const auto image = c.text ("image"))
                if (inside (folder, *image, "The voice's picture").existsAsFile())
                    v.image = *image;

            if (const auto* subbanks = c.find ("subbanks"); subbanks != nullptr && subbanks->isSequence())
                for (const auto& s : subbanks->items)
                    v.subbanks.push_back ({ s.text ("color").value_or (""), s.text ("suffix").value_or ("") });
        }
        catch (const yaml::Error& e)
        {
            fail (juce::String::fromUTF8 (e.what()) + " (" + character.getFullPathName() + ")");
        }
    }

    if (! folder.getChildFile ("dsconfig.yaml").existsAsFile())
        fail (folder.getFullPathName() + " has no dsconfig.yaml: it isn't a DiffSinger voice");

    v.acoustic = loadFolder (folder, language);

    if (v.acoustic.config.acoustic.empty())
        fail ("dsconfig.yaml names no acoustic model, the model that sings (" + folder.getFullPathName() + ")");

    v.acoustic.model = existing (folder, v.acoustic.config.acoustic, "The acoustic model");

    v.duration = loadPredictor (folder, "dsdur", &Config::dur, v.acoustic, language);
    v.pitch = loadPredictor (folder, "dspitch", &Config::pitch, v.acoustic, language);
    v.variance = loadPredictor (folder, "dsvariance", &Config::variance, v.acoustic, language);

    // Lyrics are spelled with the phonemizer folder's dictionary: without one, nothing can be sung.
    if (v.phonemizer().dictionary.symbols.empty())
        fail ("The voice has no pronunciation dictionary (dsdict.yaml) in " + v.phonemizer().path.getFullPathName());

    v.languages = languagesIn (v.phonemizer());

    // The acoustic model's curves come from the variance model: check it predicts each one now,
    // not halfway through a render.
    const auto& a = v.acoustic.config;
    const struct { bool needed; bool Config::* predicts; const char* name; } curves[] = {
        { a.useEnergyEmbed, &Config::predictEnergy, "energy" },
        { a.useBreathinessEmbed, &Config::predictBreathiness, "breathiness" },
        { a.useVoicingEmbed, &Config::predictVoicing, "voicing" },
        { a.useTensionEmbed, &Config::predictTension, "tension" },
    };

    for (const auto& curve : curves)
    {
        if (! curve.needed)
            continue;

        if (! v.variance)
            fail ("The voice's acoustic model needs a " + juce::String (curve.name)
                  + " curve, but the voice has no variance model (dsvariance) to predict it");

        if (! (v.variance->config.*(curve.predicts)))
            fail ("The voice's acoustic model needs a " + juce::String (curve.name)
                  + " curve, but its variance model doesn't predict one");
    }

    return v;
}

//==============================================================================
Vocoder loadVocoder (const juce::File& folder)
{
    const auto file = folder.getChildFile ("vocoder.yaml");

    if (! file.existsAsFile())
        fail (folder.getFullPathName() + " has no vocoder.yaml: it isn't a vocoder");

    const auto n = readYaml (file, maxSettingsBytes);

    Vocoder v;
    v.folder = folder;

    try
    {
        if (! n.isMap())
            fail ("vocoder.yaml should be a list of settings");

        v.name = n.text ("name").value_or ("vocoder");
        v.mel = readMel (n);
        v.pitchControllable = n.boolean ("pitch_controllable").value_or (false);
        v.model = existing (folder, n.text ("model").value_or ("model.onnx"), "The vocoder's model");
    }
    catch (const yaml::Error& e)
    {
        fail (juce::String::fromUTF8 (e.what()) + " (" + file.getFullPathName() + ")");
    }
    catch (const VoiceError& e)
    {
        fail (juce::String::fromUTF8 (e.what()) + " (" + file.getFullPathName() + ")");
    }

    return v;
}

Vocoder findVocoder (const Voice& voice, const juce::File& vocodersFolder)
{
    if (const auto bundled = voice.folder.getChildFile ("dsvocoder"); bundled.getChildFile ("vocoder.yaml").existsAsFile())
    {
        if (bundled.isSymbolicLink())
            fail ("dsvocoder is a link; Label only reads files inside the folder they came in");

        return loadVocoder (bundled);
    }

    const auto& name = voice.acoustic.config.vocoder;

    if (name.empty())
        fail ("The voice " + inQuotes (voice.name) + " neither includes a vocoder nor names one in dsconfig.yaml");

    const auto folderName = juce::String::fromUTF8 (name.c_str());

    if (juce::File::createLegalFileName (folderName) != folderName || folderName.containsAnyOf ("/\\")
        || folderName == "." || folderName == "..")
        fail ("dsconfig.yaml names the vocoder " + inQuotes (name) + ", which isn't a folder name");

    const auto folder = vocodersFolder.getChildFile (folderName);

    if (vocodersFolder == juce::File() || ! folder.getChildFile ("vocoder.yaml").existsAsFile())
        fail ("The voice " + inQuotes (voice.name) + " sings through the vocoder " + inQuotes (name)
              + ", which isn't installed. Put its folder (with vocoder.yaml inside) in the vocoders folder"
              + (vocodersFolder == juce::File() ? juce::String (" (choose one with \"Needs vocoder\" in the vocal track's header)")
                                                 : " (" + vocodersFolder.getFullPathName() + ")")
              + ". The voice's own instructions say where to get it.");

    return loadVocoder (folder);
}

std::string mismatch (const Voice& voice, const Vocoder& vocoder)
{
    const auto& a = voice.acoustic.config.mel;
    const auto& b = vocoder.mel;
    juce::StringArray differences;

    const auto compare = [&] (const char* name, auto x, auto y)
    {
        if (x != y)
            differences.add (juce::String (name) + " " + juce::String (x) + " vs " + juce::String (y));
    };

    compare ("sample_rate", a.sampleRate, b.sampleRate);
    compare ("hop_size", a.hopSize, b.hopSize);
    compare ("win_size", a.winSize, b.winSize);
    compare ("fft_size", a.fftSize, b.fftSize);
    compare ("num_mel_bins", a.melBins, b.melBins);
    compare ("mel_fmin", a.fmin, b.fmin);
    compare ("mel_fmax", a.fmax, b.fmax);

    if (a.scale != b.scale)
        differences.add ("mel_scale " + juce::String (a.scale) + " vs " + juce::String (b.scale));

    if (differences.isEmpty())
        return {};

    return ("The voice " + inQuotes (voice.name) + " and the vocoder " + inQuotes (vocoder.name)
            + " were made for different audio settings (" + differences.joinIntoString (", ")
            + "), so together they would sing noise.").toStdString();
}

} // namespace label::vocal::diffsinger
