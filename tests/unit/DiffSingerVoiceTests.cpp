// Loading DiffSinger voices and vocoders from their folders (engine/vocal/diffsinger/Voice and
// Yaml; M6 step 3). The voices are tiny folders written by the tests: the settings files are
// real, the .onnx files are placeholders (models are only opened in step 5).
#include "TestHelpers.h"
#include "TestVoice.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "daw/Vocals.h"

#include "vocal/core/VocalRenderer.h"
#include "vocal/diffsinger/Voice.h"
#include "vocal/diffsinger/Yaml.h"

#include <mutex>
#include <thread>
#include <tuple>

using namespace label;
using namespace label::test;
using namespace label::vocal::diffsinger;

namespace
{
    void write (const juce::File& file, const char* text)
    {
        file.getParentDirectory().createDirectory();
        REQUIRE (file.replaceWithText (juce::String::fromUTF8 (text), false, false, "\n"));
    }

    void placeholder (const juce::File& file, size_t bytes = 16)
    {
        file.getParentDirectory().createDirectory();
        juce::MemoryBlock data (bytes, true);
        REQUIRE (file.replaceWithData (data.getData(), data.getSize()));
    }

    const char* dictionary = R"(symbols:
  - {symbol: a, type: vowel}
  - {symbol: i, type: vowel}
  - {symbol: k, type: stop}
  - {symbol: w, type: semivowel}
  - {symbol: l, type: liquid}
entries:
  - grapheme: ka
    phonemes: [k, a]
  - grapheme: kwai
    phonemes: [k, w, a, i]
  - grapheme: odd
    phonemes: [k, q, a]
)";

    /** A voice with an acoustic model, a duration predictor and a variance predictor, naming
        the vocoder "nsf_hifigan". */
    juce::File makeVoice (const juce::File& dir)
    {
        const auto voice = dir.getChildFile ("Test Singer");

        write (voice.getChildFile ("character.yaml"),
               "name: Test Singer\nauthor: Label tests\nimage: face.png\nsinger_type: diffsinger\n"
               "subbanks:\n  - color: soft\n    suffix: soft\n  - color: strong\n    suffix: strong\n");
        placeholder (voice.getChildFile ("face.png"));
        write (voice.getChildFile ("dsconfig.yaml"),
               "phonemes: phonemes.txt\nacoustic: acoustic.onnx\nvocoder: nsf_hifigan\n"
               "use_key_shift_embed: true\nuse_energy_embed: true\nuse_breathiness_embed: true\n"
               "augmentation_args:\n  random_pitch_shifting:\n    range: [-5.0, 5.0]\n"
               "use_variable_depth: true\nmax_depth: 0.6\nuse_continuous_acceleration: true\n"
               "sample_rate: 44100\nhop_size: 512\nnum_mel_bins: 128\nmel_base: e\n");
        write (voice.getChildFile ("phonemes.txt"), "SP\nAP\na\ni\nk\nw\nl\n");
        write (voice.getChildFile ("dsdict.yaml"), dictionary);
        placeholder (voice.getChildFile ("acoustic.onnx"));

        // The duration predictor has its own phoneme numbers and no dictionary of its own.
        write (voice.getChildFile ("dsdur/dsconfig.yaml"),
               "phonemes: phonemes.json\nlinguistic: linguistic.onnx\ndur: dur.onnx\ndur_type: rel\n");
        write (voice.getChildFile ("dsdur/phonemes.json"), R"({"SP": 0, "AP": 1, "k": 2, "a": 3, "i": 4, "w": 5, "l": 6})");
        placeholder (voice.getChildFile ("dsdur/linguistic.onnx"));
        placeholder (voice.getChildFile ("dsdur/dur.onnx"));

        write (voice.getChildFile ("dsvariance/dsconfig.yaml"),
               "phonemes: phonemes.txt\nlinguistic: linguistic.onnx\nvariance: variance.onnx\n"
               "predict_energy: yes\npredict_breathiness: yes\n");
        write (voice.getChildFile ("dsvariance/phonemes.txt"), "SP\nAP\na\ni\nk\nw\nl\n");
        placeholder (voice.getChildFile ("dsvariance/linguistic.onnx"));
        placeholder (voice.getChildFile ("dsvariance/variance.onnx"));
        return voice;
    }

    juce::File makeVocoder (const juce::File& folder, const char* extra = "")
    {
        write (folder.getChildFile ("vocoder.yaml"),
               (juce::String ("name: nsf_hifigan\nmodel: nsf.onnx\nsample_rate: 44100\nhop_size: 512\n"
                              "num_mel_bins: 128\nmel_base: \"10\"\n") + extra).toRawUTF8());
        placeholder (folder.getChildFile ("nsf.onnx"));
        return folder;
    }

    std::string errorOf (const std::function<void()>& f)
    {
        try
        {
            f();
        }
        catch (const std::exception& e)
        {
            return e.what();
        }

        return {};
    }

    bool contains (const std::string& text, const char* part)    { return text.find (part) != std::string::npos; }
}

TEST_CASE ("YAML: maps, lists, flow lists, quoting and types")
{
    const auto n = yaml::parse ("\xEF\xBB\xBF" "name: \"Teto: AI\"\ncount: 12\nratio: 0.5\non: yes\nlist: [a, 'b c']\n"
                                "items:\n  - x\n  - y\nempty:\nnull_value: ~\n");

    CHECK (n.text ("name") == std::optional<std::string> ("Teto: AI"));
    CHECK (n.integer ("count") == std::optional<long long> (12));
    CHECK (n.number ("ratio") == std::optional<double> (0.5));
    CHECK (n.boolean ("on") == std::optional<bool> (true));
    CHECK (n.texts ("list") == std::optional<std::vector<std::string>> ({ "a", "b c" }));
    CHECK (n.texts ("items") == std::optional<std::vector<std::string>> ({ "x", "y" }));
    CHECK_FALSE (n.text ("empty").has_value());
    CHECK_FALSE (n.text ("null_value").has_value());
    CHECK_FALSE (n.text ("missing").has_value());

    CHECK_THROWS_AS (n.integer ("ratio"), yaml::Error);
    CHECK_THROWS_AS (n.boolean ("name"), yaml::Error);
    CHECK_THROWS_AS (n.text ("list"), yaml::Error);
    CHECK_THROWS_AS (n.texts ("name"), yaml::Error);
}

TEST_CASE ("YAML: what Label refuses to read")
{
    // Broken YAML is an error, not a crash.
    CHECK_THROWS_AS (yaml::parse ("a: [1, 2\nb: c\n", "broken.yaml"), yaml::Error);
    CHECK (contains (errorOf ([] { yaml::parse ("a: [1, 2\n", "broken.yaml"); }), "broken.yaml"));

    // Anchors and aliases can turn a small file into a huge one: refused, not expanded.
    CHECK_THROWS_AS (yaml::parse ("a: &x [1, 2]\nb: *x\n"), yaml::Error);
    CHECK_THROWS_AS (yaml::parse ("a: &x {k: 1}\nb:\n  <<: *x\n"), yaml::Error);

    // Deep nesting is refused before it can run Label out of stack.
    std::string deep;

    for (int i = 0; i < 100; ++i)
        deep += "[";

    for (int i = 0; i < 100; ++i)
        deep += "]";

    CHECK_THROWS_AS (yaml::parse (deep), yaml::Error);

    CHECK (yaml::parse ("").isNull());
}

TEST_CASE ("DiffSinger voice: a folder is recognised by character.yaml or dsconfig.yaml")
{
    TempFolder temp;
    const auto voice = makeVoice (temp.dir);
    CHECK (isDiffSingerVoice (voice));

    const auto older = temp.dir.getChildFile ("Older");
    write (older.getChildFile ("dsconfig.yaml"), "acoustic: a.onnx\n");
    CHECK (isDiffSingerVoice (older));

    const auto utau = temp.dir.getChildFile ("UTAU bank");
    write (utau.getChildFile ("character.yaml"), "name: Teto\n");
    write (utau.getChildFile ("oto.ini"), "");
    CHECK_FALSE (isDiffSingerVoice (utau));
    CHECK_FALSE (isDiffSingerVoice (temp.dir.getChildFile ("nothing here")));
}

TEST_CASE ("DiffSinger voice: loads its settings, phoneme lists, dictionary and predictors")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    const auto voice = loadVoice (folder);

    CHECK (voice.name == "Test Singer");
    CHECK (voice.author == "Label tests");
    CHECK (voice.image == "face.png");
    REQUIRE (voice.subbanks.size() == 2);
    CHECK (voice.subbanks[1].suffix == "strong");

    const auto& a = voice.acoustic.config;
    CHECK (voice.acoustic.model == folder.getChildFile ("acoustic.onnx"));
    CHECK (a.vocoder == "nsf_hifigan");
    CHECK (a.useKeyShiftEmbed);
    CHECK (a.useEnergyEmbed);
    CHECK_FALSE (a.useTensionEmbed);
    CHECK (a.keyShiftLow == -5.0f);
    CHECK (a.keyShiftHigh == 5.0f);
    CHECK (a.useVariableDepth);
    CHECK (a.maxDepth == doctest::Approx (0.6));
    CHECK (a.mel.base == "e");
    CHECK (a.mel.frameSeconds() == doctest::Approx (512.0 / 44100.0));

    // The acoustic folder's phoneme numbers come from phonemes.txt, line by line.
    CHECK (voice.acoustic.dictionary.tokens.at ("SP") == 0);
    CHECK (voice.acoustic.dictionary.tokens.at ("l") == 6);
    CHECK (voice.acoustic.dictionary.isVowel ("a"));
    CHECK (voice.acoustic.dictionary.isGlide ("w"));
    CHECK (voice.acoustic.dictionary.isGlide ("l"));
    CHECK_FALSE (voice.acoustic.dictionary.isVowel ("k"));
    CHECK (voice.acoustic.dictionary.words.at ("kwai") == std::vector<std::string> { "k", "w", "a", "i" });
    // A phoneme the dictionary doesn't declare is dropped from its word, as OpenUtau does.
    CHECK (voice.acoustic.dictionary.words.at ("odd") == std::vector<std::string> { "k", "a" });

    // The duration predictor: its own numbers (from JSON), the voice's dictionary.
    REQUIRE (voice.duration.has_value());
    CHECK (voice.duration->dictionary.tokens.at ("k") == 2);
    CHECK (voice.duration->dictionary.words.count ("ka") == 1);
    CHECK (voice.duration->config.durType == "rel");
    CHECK (voice.duration->linguistic == folder.getChildFile ("dsdur/linguistic.onnx"));
    CHECK (voice.duration->model == folder.getChildFile ("dsdur/dur.onnx"));
    CHECK (&voice.phonemizer() == &*voice.duration);

    CHECK_FALSE (voice.pitch.has_value());
    REQUIRE (voice.variance.has_value());
    CHECK (voice.variance->config.predictEnergy);

    // The dictionary spells lyrics for step 4's phonemizer.
    const auto p = phonemize ({ { 0.0, 1.0, 60, "kwai" } }, voice.phonemizer().dictionary);
    CHECK (p.phones.size() == 5);
    CHECK (p.unrecognised.empty());
}

TEST_CASE ("DiffSinger voice: a language picks its own dictionary and phoneme prefix")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    write (folder.getChildFile ("dsdict-en.yaml"),
           "symbols:\n  - {symbol: en/ah, type: vowel}\nentries:\n  - {grapheme: a, phonemes: [en/ah]}\n");
    write (folder.getChildFile ("dsdur/dsdict-en.yaml"),
           "symbols:\n  - {symbol: en/ah, type: vowel}\nentries:\n  - {grapheme: a, phonemes: [en/ah]}\n");
    write (folder.getChildFile ("dsdur/phonemes.json"), R"({"SP": 0, "AP": 1, "en/ah": 2})");
    write (folder.getChildFile ("dsdur/languages.json"), R"({"en": 1, "ja": 2})");
    write (folder.getChildFile ("dsdur/dsconfig.yaml"),
           "phonemes: phonemes.json\nlinguistic: linguistic.onnx\ndur: dur.onnx\nuse_lang_id: true\nlanguages: languages.json\n");

    const auto voice = loadVoice (folder, "en");
    REQUIRE (voice.duration.has_value());
    CHECK (voice.duration->languages.at ("ja") == 2);
    CHECK (voice.languages == std::vector<std::string> { "en", "ja" }); // what a track can be set to
    CHECK (voice.duration->dictionary.language == "en");
    CHECK (voice.duration->dictionary.spell ("ah") == std::optional<std::string> ("en/ah"));
    CHECK (voice.duration->dictionary.words.at ("a") == std::vector<std::string> { "en/ah" });
}

TEST_CASE ("DiffSinger voice: one without language numbers has the languages of its dictionaries")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    CHECK (loadVoice (folder).languages.empty());

    // The lyrics are spelled with the duration model's dictionaries.
    const auto dictionary = "symbols:\n  - {symbol: a, type: vowel}\nentries:\n  - {grapheme: a, phonemes: [a]}\n";
    write (folder.getChildFile ("dsdur/dsdict-zh.yaml"), dictionary);
    write (folder.getChildFile ("dsdur/dsdict-en.yaml"), dictionary);
    CHECK (loadVoice (folder).languages == std::vector<std::string> { "en", "zh" });
}

TEST_CASE ("DiffSinger voice: names that point outside the folder are refused")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    placeholder (temp.dir.getChildFile ("elsewhere.onnx"));

    for (const auto* name : { "../elsewhere.onnx", "..\\elsewhere.onnx", "sub/../../elsewhere.onnx" })
    {
        CAPTURE (name);
        write (folder.getChildFile ("dsconfig.yaml"), (juce::String ("acoustic: '") + name + "'\n").toRawUTF8());
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "outside its own folder"));
    }

    const auto absolute = temp.dir.getChildFile ("elsewhere.onnx").getFullPathName().replace ("\\", "/");
    write (folder.getChildFile ("dsconfig.yaml"), ("acoustic: '" + absolute + "'\n").toRawUTF8());
    CHECK (contains (errorOf ([&] { loadVoice (folder); }), "outside its own folder"));
}

TEST_CASE ("DiffSinger voice: a model folder may use files beside it in the voice, never outside it")
{
    // As CHiAKi's dsdur does: "../files/dur.onnx".
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    REQUIRE (folder.getChildFile ("files").createDirectory());
    folder.getChildFile ("dsdur/dur.onnx").moveFileTo (folder.getChildFile ("files/dur.onnx"));
    folder.getChildFile ("dsdur/phonemes.json").moveFileTo (folder.getChildFile ("files/phonemes-dur.json"));
    write (folder.getChildFile ("dsdur/dsconfig.yaml"),
           "phonemes: ../files/phonemes-dur.json\nlinguistic: linguistic.onnx\ndur: ../files/dur.onnx\ndur_type: rel\n");

    const auto voice = loadVoice (folder);
    REQUIRE (voice.duration.has_value());
    CHECK (voice.duration->model == folder.getChildFile ("files/dur.onnx"));
    CHECK (voice.duration->dictionary.tokens.count ("k") == 1);

    placeholder (temp.dir.getChildFile ("elsewhere.onnx"));
    write (folder.getChildFile ("dsdur/dsconfig.yaml"),
           "phonemes: ../files/phonemes-dur.json\nlinguistic: linguistic.onnx\ndur: ../../elsewhere.onnx\ndur_type: rel\n");
    CHECK (contains (errorOf ([&] { loadVoice (folder); }), "outside its own folder"));
}

TEST_CASE ("DiffSinger voice: broken or missing pieces say what is wrong")
{
    TempFolder temp;

    SUBCASE ("no acoustic model file")
    {
        const auto folder = makeVoice (temp.dir);
        folder.getChildFile ("acoustic.onnx").deleteFile();
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "The acoustic model \"acoustic.onnx\" is missing"));
    }

    SUBCASE ("no dsconfig.yaml")
    {
        const auto folder = temp.dir.getChildFile ("Not a voice");
        folder.createDirectory();
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "isn't a DiffSinger voice"));
    }

    SUBCASE ("a broken dsconfig.yaml names the file")
    {
        const auto folder = makeVoice (temp.dir);
        write (folder.getChildFile ("dsconfig.yaml"), "acoustic: [a.onnx\n");
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "dsconfig.yaml"));
    }

    SUBCASE ("settings out of range")
    {
        CHECK (contains (errorOf ([] { readConfig ("num_mel_bins: 4096\n"); }), "num_mel_bins"));
        CHECK (contains (errorOf ([] { readConfig ("sample_rate: 0\n"); }), "sample_rate"));
        CHECK (contains (errorOf ([] { readConfig ("mel_base: 2\n"); }), "mel_base"));
        CHECK (contains (errorOf ([] { readConfig ("dur_type: sometimes\n"); }), "dur_type"));
        CHECK (contains (errorOf ([] { readConfig ("augmentation_args:\n  random_pitch_shifting:\n    range: [2, 5]\n"); }), "range"));
        CHECK (contains (errorOf ([] { readConfig ("use_energy_embed: maybe\n"); }), "use_energy_embed"));
        CHECK (readConfig ("").mel.sampleRate == 44100);
    }

    SUBCASE ("the acoustic model needs a curve no predictor makes")
    {
        const auto folder = makeVoice (temp.dir);
        auto text = folder.getChildFile ("dsconfig.yaml").loadFileAsString() + "use_tension_embed: true\n";
        write (folder.getChildFile ("dsconfig.yaml"), text.toRawUTF8());
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "tension curve, but its variance model doesn't predict one"));

        folder.getChildFile ("dsvariance").deleteRecursively();
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "no variance model"));
    }

    SUBCASE ("no dictionary anywhere")
    {
        const auto folder = makeVoice (temp.dir);
        folder.getChildFile ("dsdict.yaml").deleteFile();
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "no pronunciation dictionary"));
    }

    SUBCASE ("a speaker embedding of the wrong size")
    {
        const auto folder = makeVoice (temp.dir);
        auto text = folder.getChildFile ("dsconfig.yaml").loadFileAsString() + "speakers: [soft]\nhidden_size: 4\n";
        write (folder.getChildFile ("dsconfig.yaml"), text.toRawUTF8());
        placeholder (folder.getChildFile ("soft.emb"), 15);
        CHECK (contains (errorOf ([&] { loadVoice (folder); }), "hidden_size"));

        placeholder (folder.getChildFile ("soft.emb"), 16);
        const auto voice = loadVoice (folder);
        REQUIRE (voice.acoustic.speakers.size() == 1);
        CHECK (voice.acoustic.speakers[0].embedding == folder.getChildFile ("soft.emb"));
    }
}

TEST_CASE ("DiffSinger vocoder: the voice's own first, then the one it names from the vocoders folder")
{
    TempFolder temp;
    const auto voiceFolder = makeVoice (temp.dir);
    const auto voice = loadVoice (voiceFolder);
    const auto vocoders = temp.dir.getChildFile ("Vocoders");

    // Not installed: the message says which one and where it goes.
    const auto missing = errorOf ([&] { findVocoder (voice, vocoders); });
    CHECK (contains (missing, "\"nsf_hifigan\", which isn't installed"));
    CHECK (contains (missing, vocoders.getFullPathName().toRawUTF8()));
    CHECK (contains (errorOf ([&] { findVocoder (voice, {}); }), "choose one with \"Needs vocoder\" in the vocal track's header"));

    // Installed in the vocoders folder.
    makeVocoder (vocoders.getChildFile ("nsf_hifigan"));
    const auto installed = findVocoder (voice, vocoders);
    CHECK (installed.name == "nsf_hifigan");
    CHECK (installed.model == vocoders.getChildFile ("nsf_hifigan/nsf.onnx"));
    CHECK (installed.mel.base == "10");
    // Only mel_base differs (e vs 10): the mel values are converted, so they fit.
    CHECK (mismatch (voice, installed).empty());

    // Bundled in the voice: used even though the named one is installed.
    makeVocoder (voiceFolder.getChildFile ("dsvocoder"), "pitch_controllable: true\n");
    const auto bundled = findVocoder (voice, vocoders);
    CHECK (bundled.folder == voiceFolder.getChildFile ("dsvocoder"));
    CHECK (bundled.pitchControllable);
}

TEST_CASE ("DiffSinger vocoder: different audio settings and bad names are caught")
{
    TempFolder temp;
    const auto voice = loadVoice (makeVoice (temp.dir));
    const auto vocoders = temp.dir.getChildFile ("Vocoders");

    makeVocoder (vocoders.getChildFile ("nsf_hifigan"), "hop_size: 256\n");
    write (vocoders.getChildFile ("nsf_hifigan/vocoder.yaml"),
           "name: nsf_hifigan\nmodel: nsf.onnx\nsample_rate: 48000\nhop_size: 256\nnum_mel_bins: 128\n");
    const auto different = findVocoder (voice, vocoders);
    const auto why = mismatch (voice, different);
    CHECK (contains (why, "sample_rate 44100 vs 48000"));
    CHECK (contains (why, "hop_size 512 vs 256"));

    write (vocoders.getChildFile ("nsf_hifigan/vocoder.yaml"), "model: ../../escape.onnx\n");
    CHECK (contains (errorOf ([&] { findVocoder (voice, vocoders); }), "outside its own folder"));

    write (vocoders.getChildFile ("nsf_hifigan/vocoder.yaml"), "model: nsf.onnx\nnum_mel_bins: 1000\n");
    CHECK (contains (errorOf ([&] { findVocoder (voice, vocoders); }), "num_mel_bins"));

    auto renamed = voice;
    renamed.acoustic.config.vocoder = "../nsf_hifigan";
    CHECK (contains (errorOf ([&] { findVocoder (renamed, vocoders); }), "isn't a folder name"));
}

TEST_CASE ("DiffSinger in the vocal engine: told apart from UTAU banks, loaded once, reloaded when changed")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    juce::SharedResourcePointer<vocal::VocalEngine> engine;

    CHECK (engine->isDiffSinger (folder));
    CHECK_FALSE (engine->isDiffSinger (sharedTestVoicebank()));

    juce::String error;
    const auto first = engine->getDiffSingerVoice (folder, "ja", error);
    REQUIRE (first != nullptr);
    CHECK (error.isEmpty());
    CHECK (engine->getDiffSingerVoice (folder, "ja", error) == first); // cached

    // Editing dsconfig.yaml loads the voice again.
    const auto config = folder.getChildFile ("dsconfig.yaml");
    write (config, (config.loadFileAsString() + "use_tension_embed: false\n").toRawUTF8());
    config.setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (5));
    const auto second = engine->getDiffSingerVoice (folder, "ja", error);
    REQUIRE (second != nullptr);
    CHECK (second != first);

    // A broken voice says why.
    folder.getChildFile ("acoustic.onnx").deleteFile();
    config.setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (10));
    CHECK (engine->getDiffSingerVoice (folder, "ja", error) == nullptr);
    CHECK (error.contains ("acoustic model"));
}

TEST_CASE ("DiffSinger on a vocal track: without its vocoder it says which; with broken models it stays silent and says why")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);

    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
    auto* vocal = vocals::pluginOf (*track);
    REQUIRE (vocal != nullptr);
    vocal->setVoiceFolder (folder, nullptr);

    auto clip = track->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
    REQUIRE (clip != nullptr);
    auto* note = clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    REQUIRE (note != nullptr);
    vocals::setLyric (*note, "ka", nullptr);

    juce::SharedResourcePointer<vocal::VocalEngine> vocalEngine;
    const auto usersVocoders = vocalEngine->getVocodersFolder();
    vocalEngine->setVocodersFolder ({});

    // No vocoders folder: the track says which vocoder to install, and sings nothing.
    const auto message = vocals::updateRenderer (*track);
    CHECK (message.contains ("\"nsf_hifigan\", which isn't installed"));
    CHECK (vocal->getRenderer().getStatus().phrases == 0);

    // With the vocoder, the phrase goes to the voice helper. This test voice's models are
    // placeholders, so the helper can't load them: the phrase counts as done (an export doesn't
    // wait for it forever), stays silent, and the track says why.
    const auto vocoders = temp.dir.getChildFile ("Vocoders");
    makeVocoder (vocoders.getChildFile ("nsf_hifigan"));
    vocalEngine->setVocodersFolder (vocoders);
    CHECK (vocals::updateRenderer (*track).isEmpty());

    auto& renderer = vocal->getRenderer();
    CHECK (waitFor ([&] { const auto s = renderer.getStatus(); return s.phrases == 1 && s.isReady(); }, 60000));
    const auto status = renderer.getStatus();
    CHECK (status.problem.contains ("linguistic.onnx"));
    MESSAGE ("the track says: " << status.problem);

    juce::AudioBuffer<float> out (1, 44100 * 2);
    out.clear();
    renderer.render (1.0, 44100.0, out, 0, out.getNumSamples());
    CHECK (out.getMagnitude (0, out.getNumSamples()) == 0.0f);

    vocalEngine->setVocodersFolder (usersVocoders);

    // A folder that is neither kind still says it isn't a voicebank.
    const auto empty = temp.dir.getChildFile ("Empty");
    empty.createDirectory();
    vocal->setVoiceFolder (empty, nullptr);
    CHECK (vocals::updateRenderer (*track).isNotEmpty());
}

TEST_CASE ("a UTAU voice and a DiffSinger voice on one track: each clip goes to its own voice")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    const auto vocoders = temp.dir.getChildFile ("Vocoders");
    makeVocoder (vocoders.getChildFile ("nsf_hifigan"));

    juce::SharedResourcePointer<vocal::VocalEngine> vocalEngine;
    const auto usersVocoders = vocalEngine->getVocodersFolder();
    vocalEngine->setVocodersFolder (vocoders);

    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
    auto* vocal = vocals::pluginOf (*track);
    REQUIRE (vocal != nullptr);
    vocal->setVoiceFolder (sharedTestVoicebank(), nullptr); // the track: UTAU

    // Her line (the track's UTAU voice) at 1 s, his (a DiffSinger voice) at 4 s.
    for (const auto [name, from] : { std::pair<const char*, double> { "Her", 1.0 }, { "Him", 4.0 } })
    {
        auto clip = track->insertMIDIClip (name, { tracktion::TimePosition::fromSeconds (from), tracktion::TimePosition::fromSeconds (from + 1.0) }, nullptr);
        REQUIRE (clip != nullptr);
        auto* note = clip->getSequence().addNote (69, tracktion::BeatPosition::fromBeats (0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        REQUIRE (note != nullptr);
        vocals::setLyric (*note, juce::String::fromUTF8 ("か"), nullptr);

        if (from > 2.0)
            vocals::setVoicePath (*clip, folder.getFullPathName(), nullptr);
    }

    CHECK (vocals::updateRenderer (*track).isEmpty());
    auto& renderer = vocal->getRenderer();
    REQUIRE (waitFor ([&] { const auto s = renderer.getStatus(); return s.phrases == 2 && s.isReady(); }, 60000));

    // His phrase went to the voice helper (whose placeholder models can't load); hers was sung.
    CHECK (renderer.getStatus().problem.contains ("linguistic.onnx"));

    const auto level = [&] (double from, double to)
    {
        juce::AudioBuffer<float> out (1, (int) ((to - from) * 44100.0));
        out.clear();
        renderer.render (from, 44100.0, out, 0, out.getNumSamples());
        return out.getMagnitude (0, 0, out.getNumSamples());
    };

    CHECK (level (1.0, 1.6) > 0.05f);
    CHECK (level (3.8, 5.5) == 0.0f);

    vocalEngine->setVocodersFolder (usersVocoders);
}

TEST_CASE ("DiffSinger voice colours: named by character.yaml, found in every folder of the voice")
{
    TempFolder temp;
    const auto folder = makeVoice (temp.dir);
    CHECK (coloursOf (loadVoice (folder)).empty()); // no speakers: nothing to choose

    const auto settings = folder.getChildFile ("dsconfig.yaml");
    const auto one = settings.loadFileAsString();
    placeholder (folder.getChildFile ("embeds/soft.emb"), 1024);
    placeholder (folder.getChildFile ("embeds/strong.emb"), 1024);
    placeholder (folder.getChildFile ("embeds/plain.emb"), 1024);

    write (settings, (one + "speakers:\n  - embeds/soft\n").toRawUTF8());
    CHECK (coloursOf (loadVoice (folder)).empty()); // one speaker: the same

    write (settings, (one + "speakers:\n  - embeds/plain\n  - embeds/strong\n  - embeds/soft\n").toRawUTF8());
    write (folder.getChildFile ("character.yaml"), "name: Test Singer\nsinger_type: diffsinger\n"
                                                   "subbanks:\n  - color: Whisper\n    suffix: soft\n  - color: \"\"\n    suffix: embeds/plain\n");
    const auto voice = loadVoice (folder);
    const auto colours = coloursOf (voice);
    REQUIRE (colours.size() == 3);
    CHECK (colours[0].speaker == "embeds/plain");
    CHECK (colours[0].name == "plain");
    CHECK (colours[1].name == "strong");
    CHECK (colours[2].speaker == "embeds/soft");
    CHECK (colours[2].name == "Whisper");

    CHECK (speakerNamed (voice.acoustic, "embeds/strong") == 1);
    CHECK (speakerNamed (voice.acoustic, "") == 0);
    CHECK (speakerNamed (voice.acoustic, "gone") == 0);

    // A predictor lists its own, in its own order and folder.
    ModelFolder predictor;
    predictor.speakers = { { "soft", {} }, { "strong", {} } };
    CHECK (speakerNamed (predictor, "embeds/strong") == 1);
    CHECK (speakerNamed (predictor, "embeds/plain") == 0);
}

TEST_CASE ("DiffSinger voice colours: the track sings in one, a clip in another, and the song keeps both")
{
    // Models that pass the speaker's numbers on to the audio (tools/onnx/make-test-model.py).
    const auto besideTests = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    TempFolder temp;
    const auto folder = temp.dir.getChildFile ("Two Colours");
    write (folder.getChildFile ("character.yaml"), "name: Two Colours\nsinger_type: diffsinger\n");
    write (folder.getChildFile ("dsconfig.yaml"), "phonemes: phonemes.txt\nacoustic: acoustic.onnx\nvocoder: passes_on\nhidden_size: 512\n"
                                                  "speakers: [soft, power]\nsample_rate: 44100\nhop_size: 512\n");
    write (folder.getChildFile ("phonemes.txt"), "SP\nAP\na\ni\nk\nw\nl\n");
    write (folder.getChildFile ("dsdict.yaml"), dictionary);
    REQUIRE (besideTests.getSiblingFile ("speaker-mel.onnx").copyFileTo (folder.getChildFile ("acoustic.onnx")));

    for (const auto [name, level] : { std::pair<const char*, float> { "soft.emb", 0.125f }, { "power.emb", 0.5f } })
    {
        const std::vector<float> numbers (512, level);
        REQUIRE (folder.getChildFile (name).replaceWithData (numbers.data(), numbers.size() * sizeof (float)));
    }

    const auto vocoders = temp.dir.getChildFile ("Vocoders");
    write (vocoders.getChildFile ("passes_on/vocoder.yaml"), "name: passes_on\nmodel: wave.onnx\nsample_rate: 44100\nhop_size: 512\n");
    REQUIRE (besideTests.getSiblingFile ("mel-wave.onnx").copyFileTo (vocoders.getChildFile ("passes_on/wave.onnx")));

    juce::SharedResourcePointer<vocal::VocalEngine> vocalEngine;
    const auto usersVocoders = vocalEngine->getVocodersFolder();
    vocalEngine->setVocodersFolder (vocoders);

    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
    auto* vocal = vocals::pluginOf (*track);
    REQUIRE (vocal != nullptr);
    vocal->setVoiceFolder (folder, nullptr);
    te::MidiClip::Ptr verse, chorus;

    for (const auto from : { 1.0, 4.0 })
    {
        auto clip = track->insertMIDIClip (from < 2 ? "Verse" : "Chorus", { tracktion::TimePosition::fromSeconds (from), tracktion::TimePosition::fromSeconds (from + 1.0) }, nullptr);
        REQUIRE (clip != nullptr);
        auto* note = clip->getSequence().addNote (60, tracktion::BeatPosition::fromBeats (0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
        REQUIRE (note != nullptr);
        vocals::setLyric (*note, "ka", nullptr);
        (from < 2 ? verse : chorus) = clip;
    }

    const auto levels = [&]
    {
        CHECK (vocals::updateRenderer (*track).isEmpty());
        auto& renderer = vocal->getRenderer();
        REQUIRE (waitFor ([&] { const auto s = renderer.getStatus(); return s.phrases == 2 && s.isReady(); }, 60000));
        CHECK (renderer.getStatus().problem == "");

        const auto at = [&] (double from)
        {
            juce::AudioBuffer<float> out (1, 4410);
            out.clear();
            renderer.render (from, 44100.0, out, 0, out.getNumSamples());
            return (double) out.getMagnitude (0, 0, out.getNumSamples());
        };
        return std::pair (at (1.2), at (4.2));
    };

    const auto near = [] (double a, double b) { return std::abs (a - b) < 0.01; };

    auto [v, c] = levels(); // nothing chosen: both in the first
    CHECK (near (v, 0.125));
    CHECK (near (c, 0.125));

    vocal->setSpeaker ("power", nullptr); // the track
    std::tie (v, c) = levels();
    CHECK (near (v, 0.5));
    CHECK (near (c, 0.5));

    vocals::setVoicePath (*verse, folder.getFullPathName(), nullptr); // a clip's own voice starts in its first
    std::tie (v, c) = levels();
    CHECK (near (v, 0.125));
    CHECK (near (c, 0.5));

    vocal->setSpeaker ({}, nullptr);
    vocals::setSpeaker (*verse, "power", nullptr);
    std::tie (v, c) = levels();
    CHECK (near (v, 0.5));
    CHECK (near (c, 0.125));

    // Saved and opened again; and gone with the clip's voice.
    vocal->setSpeaker ("power", nullptr);
    const auto saved = format::write (edit, temp.dir);
    auto again = Project::createUntitled (engine());
    juce::StringArray warnings;
    REQUIRE (format::read (saved, again->getEdit(), temp.dir, warnings).wasOk());
    auto* readTrack = te::getAudioTracks (again->getEdit())[0];
    CHECK (vocals::pluginOf (*readTrack)->getSpeaker() == "power");
    CHECK (vocals::speakerOf (*dynamic_cast<te::MidiClip*> (readTrack->getClips()[0])) == "power");
    CHECK (vocals::speakerOf (*dynamic_cast<te::MidiClip*> (readTrack->getClips()[1])).isEmpty());

    vocals::setVoicePath (*verse, {}, nullptr);
    CHECK (vocals::speakerOf (*verse).isEmpty());
    CHECK (vocals::sungSpeakerOf (*verse, *vocal) == "power");

    vocalEngine->setVocodersFolder (usersVocoders);
}

// A real voice the user installed (never in the repository): LABEL_DIAGNOSE_DS=<voice folder>
// [LABEL_DIAGNOSE_DS_LANGUAGE=ja]. Loads it the way Label does and prints what it found.
TEST_CASE ("DiffSinger voice: diagnose a real voice (LABEL_DIAGNOSE_DS)")
{
    const auto path = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_DS", {});

    if (path.isEmpty())
        return;

    const auto language = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_DS_LANGUAGE", "ja").toStdString();
    const juce::File folder (path);
    CHECK (isDiffSingerVoice (folder));

    const auto voice = loadVoice (folder, language);
    const auto describe = [] (const char* what, const ModelFolder& m)
    {
        MESSAGE (juce::String (what) << ": " << m.path.getFileName() << ", model " << m.model.getFileName() << " (" << m.model.getSize() / 1000000 << " MB)"
                      << (m.linguistic.exists() ? ", linguistic " + m.linguistic.getFileName() : juce::String())
                      << ", " << m.dictionary.tokens.size() << " phonemes, " << m.dictionary.symbols.size() << " dictionary symbols, "
                      << m.dictionary.words.size() << " words, " << m.languages.size() << " languages, " << m.speakers.size() << " speakers"
                      << ", frame " << m.config.mel.frameSeconds() * 1000.0 << " ms");
    };

    MESSAGE ("voice: " << juce::String::fromUTF8 (voice.name.c_str()) << " by " << juce::String::fromUTF8 (voice.author.c_str()));
    describe ("acoustic", voice.acoustic);
    if (voice.duration) describe ("duration", *voice.duration);
    if (voice.pitch) describe ("pitch", *voice.pitch);
    if (voice.variance) describe ("variance", *voice.variance);
    const auto& a = voice.acoustic.config;
    MESSAGE ("curves: keyShift " << a.useKeyShiftEmbed << " [" << a.keyShiftLow << ", " << a.keyShiftHigh << "], speed " << a.useSpeedEmbed
             << ", energy " << a.useEnergyEmbed << ", breathiness " << a.useBreathinessEmbed << ", voicing " << a.useVoicingEmbed
             << ", tension " << a.useTensionEmbed << "; depth " << a.useVariableDepth << " max " << a.maxDepth
             << ", continuous " << a.useContinuousAcceleration);

    const auto vocoder = findVocoder (voice, {});
    MESSAGE ("vocoder: " << juce::String::fromUTF8 (vocoder.name.c_str()) << " at " << vocoder.folder.getFullPathName()
             << ", mismatch: " << (mismatch (voice, vocoder).empty() ? juce::String ("none") : juce::String::fromUTF8 (mismatch (voice, vocoder).c_str())));

    // A few Japanese lyrics through the voice's own dictionary (step 4).
    const auto p = phonemize ({ { 0.0, 0.5, 69, juce::String::fromUTF8 ("さ") }, { 0.5, 1.0, 71, juce::String::fromUTF8 ("く") },
                                { 1.0, 1.5, 72, juce::String::fromUTF8 ("ら") } }, voice.phonemizer().dictionary);
    juce::String spelled;
    for (const auto& phone : p.phones)
        spelled << juce::String::fromUTF8 (phone.symbol.c_str()) << " ";
    MESSAGE ("さくら -> " << spelled << "(" << (int) p.unrecognised.size() << " unrecognised)");
}

TEST_CASE ("DiffSinger pitch lines are resampled onto Label's 5 ms frames")
{
    // A line rising one semitone per frame of 10 ms, over 50 ms of audio.
    const auto frames = vocal::toLabelFrames ({ 60, 61, 62, 63, 64, 65 }, 0.010, 0.050);
    REQUIRE (frames.size() == 10);
    CHECK (frames[0] == doctest::Approx (60.0f));
    CHECK (frames[1] == doctest::Approx (60.5f));
    CHECK (frames[2] == doctest::Approx (61.0f));
    CHECK (frames[9] == doctest::Approx (64.5f));
    CHECK (vocal::toLabelFrames ({}, 0.010, 0.050).empty());
}

// A real voice on a vocal track, sung through the whole render cache (opt-in, as above):
// LABEL_DIAGNOSE_DS=<voice folder>. Checks the track sings, where it should, and keeps its timing.
TEST_CASE ("DiffSinger on a vocal track: a real voice sings (LABEL_DIAGNOSE_DS)")
{
    const auto path = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_DS", {});

    if (path.isEmpty())
        return;

    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
    REQUIRE (track != nullptr);
    instruments::setKind (*track, "vocal");
    track->pluginList.insertPlugin (vocals::create (edit), 0, nullptr);
    auto* vocal = vocals::pluginOf (*track);
    REQUIRE (vocal != nullptr);
    vocal->setVoiceFolder (juce::File (path), nullptr);

    // さ く ら at 120 bpm (one beat = 0.5 s) from 1 s: A4 A4 B4 (two beats).
    auto clip = track->insertMIDIClip ("Verse", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
    REQUIRE (clip != nullptr);
    const char* lyrics[] { "さ", "く", "ら" };
    const int pitches[] { 69, 69, 71 };
    const double beats[] { 0, 1, 2 }, lengths[] { 1, 1, 2 };

    for (int i = 0; i < 3; ++i)
    {
        auto* note = clip->getSequence().addNote (pitches[i], tracktion::BeatPosition::fromBeats (beats[i]),
                                                  tracktion::BeatDuration::fromBeats (lengths[i]), 100, 0, nullptr);
        REQUIRE (note != nullptr);
        vocals::setLyric (*note, juce::String::fromUTF8 (lyrics[i]), nullptr);
    }

    const auto started = juce::Time::getMillisecondCounterHiRes();
    CHECK (vocals::updateRenderer (*track).isEmpty());
    auto& renderer = vocal->getRenderer();
    REQUIRE (waitFor ([&] { const auto s = renderer.getStatus(); return s.phrases == 1 && s.isReady(); }, 300000));
    MESSAGE ("rendered in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - started) / 1000.0, 2) << " s");

    const auto status = renderer.getStatus();
    CHECK (status.problem.isEmpty());
    CHECK (status.missing.isEmpty());

    // Silent before the phrase (minus its lead-in), singing during it, silent after.
    const auto level = [&] (double from, double to)
    {
        juce::AudioBuffer<float> out (1, (int) ((to - from) * 44100.0));
        out.clear();
        renderer.render (from, 44100.0, out, 0, out.getNumSamples());
        return out.getRMSLevel (0, 0, out.getNumSamples());
    };

    CHECK (level (0.0, 0.7) == 0.0f);
    CHECK (level (1.1, 2.9) > 0.02f);
    CHECK (level (3.3, 4.0) < 0.001f);

    // The editor's phonemes: one per note, each starting at or just before its note.
    const auto& phonemes = renderer.getPhonemes();
    REQUIRE (phonemes.size() == 3);
    for (const auto& p : phonemes)
        MESSAGE ("note " << p.source << ": " << p.alias << " from " << juce::String (p.begin, 3) << " s");
    CHECK (phonemes[0].begin < 1.0);
    CHECK (phonemes[0].begin > 0.8);
}

namespace
{
    /** A singer that sings instantly: a constant level (0.1 for drafts, 0.5 in full) for the
        phrase's length, and counts what it was asked for. */
    class CountingSinger final : public vocal::PhraseSinger
    {
    public:
        mutable std::atomic<int> drafts { 0 }, fulls { 0 };

        juce::String identity() const override    { return "counting"; }

        vocal::RenderedPhrase sing (const vocal::Phrase& phrase, const vocal::Expression&, vocal::RenderQuality quality,
                                    juce::StringArray&, juce::String&, const std::atomic<bool>*) const override
        {
            juce::Thread::sleep (150); // long enough to see "not ready" while it renders
            (quality == vocal::RenderQuality::full ? fulls : drafts)++;

            vocal::RenderedPhrase out;
            out.start = phrase.front().start;
            const auto samples = (int) ((phrase.back().end - out.start) * vocal::voiceSampleRate);
            out.audio.setSize (1, samples);
            juce::FloatVectorOperations::fill (out.audio.getWritePointer (0), quality == vocal::RenderQuality::full ? 0.5f : 0.1f, samples);
            out.pitch.assign ((size_t) (samples / (vocal::voiceSampleRate * vocal::framePeriodMs / 1000.0)), 60.0f);
            out.basePitch = out.pitch;
            return out;
        }
    };

    float levelAt (vocal::TrackRenderer& r, double from, double to)
    {
        juce::AudioBuffer<float> out (1, (int) ((to - from) * 44100.0));
        out.clear();
        r.render (from, 44100.0, out, 0, out.getNumSamples());
        return out.getRMSLevel (0, 0, out.getNumSamples());
    }
}

TEST_CASE ("Render quality: drafts play until full renders replace them; an export waits only for full ones")
{
    auto singer = std::make_shared<CountingSinger>();
    const vocal::Phrase notes { { 1.0, 1.5, 60, "a" }, { 1.5, 2.0, 62, "a" } };
    vocal::TrackRenderer renderer;

    // Editing: a draft.
    renderer.setScore (singer, notes, {}, vocal::RenderQuality::draft);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady() && renderer.getStatus().phrases == 1; }, 10000));
    CHECK (singer->drafts == 1);
    CHECK (levelAt (renderer, 1.1, 1.9) == doctest::Approx (0.1f).epsilon (0.01));

    // Exporting: full quality is wanted, so the track isn't ready yet, but the draft keeps playing.
    renderer.setScore (singer, notes, {}, vocal::RenderQuality::full);
    CHECK_FALSE (renderer.getStatus().isReady());
    CHECK (levelAt (renderer, 1.1, 1.9) == doctest::Approx (0.1f).epsilon (0.01));
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 10000));
    CHECK (singer->fulls == 1);
    CHECK (levelAt (renderer, 1.1, 1.9) == doctest::Approx (0.5f).epsilon (0.01));

    // Back to editing: the full render stays, nothing is sung again.
    renderer.setScore (singer, notes, {}, vocal::RenderQuality::draft);
    CHECK (renderer.getStatus().isReady());
    juce::Thread::sleep (300);
    CHECK (singer->drafts == 1);
    CHECK (singer->fulls == 1);
    CHECK (levelAt (renderer, 1.1, 1.9) == doctest::Approx (0.5f).epsilon (0.01));

    // An edit sings the changed phrase as a draft again.
    renderer.setScore (singer, { { 1.0, 1.5, 60, "a" }, { 1.5, 2.0, 64, "a" } }, {}, vocal::RenderQuality::draft);
    REQUIRE (waitFor ([&] { return renderer.getStatus().isReady(); }, 10000));
    CHECK (singer->drafts == 2);
}

namespace
{
    /** A slow singer: one phrase at a time, each taking `ms` (a PC busy with other programs). While
        `stuck`, a phrase never ends until it is cancelled (a hung render). */
    class SlowSinger final : public vocal::PhraseSinger
    {
    public:
        explicit SlowSinger (int msPerPhrase) : ms (msPerPhrase) {}

        std::atomic<bool> stuck { false };

        juce::String identity() const override    { return "slow"; }

        vocal::RenderedPhrase sing (const vocal::Phrase& phrase, const vocal::Expression&, vocal::RenderQuality,
                                    juce::StringArray&, juce::String&, const std::atomic<bool>* cancel) const override
        {
            const std::scoped_lock sl (oneAtATime);
            const auto cancelled = [cancel] { return cancel != nullptr && cancel->load(); };

            // Measured on the clock, not by counting sleeps: on a busy Mac a 10 ms sleep took ~37 ms,
            // which made each 0.4 s phrase take 1.5 s and the bounce test see a stall that wasn't there.
            const auto end = juce::Time::getMillisecondCounterHiRes() + ms;

            while ((juce::Time::getMillisecondCounterHiRes() < end || stuck.load()) && ! cancelled())
                juce::Thread::sleep (10);

            vocal::RenderedPhrase out;
            out.start = phrase.front().start;
            const auto samples = (int) ((phrase.back().end - out.start) * vocal::voiceSampleRate);
            out.audio.setSize (1, samples);
            juce::FloatVectorOperations::fill (out.audio.getWritePointer (0), 0.5f, samples);
            out.pitch.assign ((size_t) (samples / (vocal::voiceSampleRate * vocal::framePeriodMs / 1000.0)), 60.0f);
            out.basePitch = out.pitch;
            return out;
        }

    private:
        const int ms;
        mutable std::mutex oneAtATime;
    };

    /** Runs `wait` on its own thread (finished phrases are published on the message thread, which
        this one keeps running) and returns what it said. */
    bool waitOnAnotherThread (std::function<bool()> wait)
    {
        std::atomic<int> said { -1 };
        std::thread t ([&] { said = wait() ? 1 : 0; });
        const auto ended = waitFor ([&] { return said.load() != -1; }, 30000);
        t.join();
        REQUIRE (ended);
        return said.load() == 1;
    }
}

TEST_CASE ("A bounce waits for slow rendering as long as phrases keep finishing, and gives up on a stuck one")
{
    // Six phrases of 0.4 s each, one at a time: 2.4 s in all, though no phrase takes a second.
    // Each at its own pitch: the cache sings a phrase once wherever it is in the song.
    auto singer = std::make_shared<SlowSinger> (400);
    std::vector<vocal::VocalNote> notes;
    for (int i = 0; i < 6; ++i)
        notes.push_back ({ i * 1.0, i * 1.0 + 0.5, 60 + i, "a" });

    vocal::TrackRenderer renderer;
    renderer.setScore (singer, notes, {}, vocal::RenderQuality::full);

    // A fixed second (what a bounce did before, with a minute) gives up on the busy PC...
    CHECK_FALSE (waitOnAnotherThread ([&] { return renderer.waitUntilReady (1000); }));
    CHECK_FALSE (renderer.getStatus().isReady());

    // ...waiting while phrases keep finishing gets the whole song, though it takes longer.
    CHECK (waitOnAnotherThread ([&] { return renderer.waitWhileRendering (1000); }));
    CHECK (renderer.getStatus().isReady());
    CHECK (renderer.getStatus().rendered == 6);

    // A stuck render: given up on once nothing has changed for the time given.
    singer->stuck = true;
    notes[2].pitch = 70;
    renderer.setScore (singer, notes, {}, vocal::RenderQuality::full);

    const auto start = juce::Time::getMillisecondCounter();
    CHECK_FALSE (waitOnAnotherThread ([&] { return renderer.waitWhileRendering (500); }));
    CHECK (juce::Time::getMillisecondCounter() - start < 5000);
    CHECK_FALSE (renderer.getStatus().isReady());
}
