// "Label Vocal", the vocal engine as a plugin (M7, docs/plan-m7.md), loaded the way another DAW
// loads it: its VST3 through JUCE's VST3 hosting, its CLAP through Label's (engine/clap). The
// plugin files are copied next to LabelTests into LabelVocal/ when the build has
// LABEL_BUILD_PLUGIN=ON; without them these tests say so and pass.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "clap/ClapFormat.h"
#include "isolation/IsolatedPlugin.h"
#include "vocal/core/VocalScore.h"

#include <thread>

#if JUCE_MAC
 #include <objc/message.h>
 #include <objc/runtime.h>
#endif

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

    juce::File pluginFolder()
    {
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("LabelVocal");
    }

    /** A host's transport, playing: from the song's start at a fixed tempo, unless told to
        change tempo at a beat, loop, or jump. Like most hosts, it reports where each block starts
        and doesn't split blocks at the loop's end. */
    struct Transport final : juce::AudioPlayHead
    {
        double bpm = 120.0;
        std::int64_t sample = 0;                    // the block's first sample since play started

        double changeBeat = -1, changeBpm = 0;      // from changeBeat on (if >= 0), changeBpm
        double loopStart = 0, loopEnd = 0;          // looping when loopEnd > loopStart
        std::vector<std::pair<std::int64_t, double>> jumps; // (sample, beat): playback continues from there

        double tempoAt (double beat) const          { return changeBeat >= 0 && beat >= changeBeat ? changeBpm : bpm; }

        double beatAt (std::int64_t at) const
        {
            std::int64_t from = 0;
            double beat = 0;
            for (const auto& [s, b] : jumps)
                if (s <= at)
                    std::tie (from, beat) = std::pair (s, b);

            auto seconds = (double) (at - from) / rate;

            if (changeBeat >= 0 && beat < changeBeat)
            {
                const auto untilChange = (changeBeat - beat) * 60.0 / bpm;
                if (seconds < untilChange)
                    return beat + seconds * bpm / 60.0;

                beat = changeBeat;
                seconds -= untilChange;
            }

            beat += seconds * tempoAt (beat) / 60.0;

            if (loopEnd > loopStart && beat >= loopEnd)
                beat = loopStart + std::fmod (beat - loopStart, loopEnd - loopStart);

            return beat;
        }

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            const auto beat = beatAt (sample);
            info.setIsPlaying (true);
            info.setBpm (tempoAt (beat));
            info.setTimeInSamples (sample);
            info.setPpqPosition (beat);
            info.setTimeSignature (TimeSignature { 4, 4 });

            if (loopEnd > loopStart)
            {
                info.setIsLooping (true);
                info.setLoopPoints (LoopPoints { loopStart, loopEnd });
            }

            return info;
        }
    };

    std::unique_ptr<juce::AudioPluginInstance> load (juce::AudioPluginFormat& format, const juce::File& file)
    {
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, file.getFullPathName());
        REQUIRE (found.size() == 1);
        CHECK (found[0]->name == "Label Vocal");
        CHECK (found[0]->isInstrument);

        juce::String error;
        auto plugin = format.createInstanceFromDescription (*found[0], rate, blockSize, error);
        REQUIRE_MESSAGE (plugin != nullptr, error);
        return plugin;
    }

    /** Step 1's state (version 1): a ValueTree with the voice; it sang a fixed test phrase. */
    juce::MemoryBlock stateVersion1 (const juce::File& voice)
    {
        juce::ValueTree state ("LabelVocal");
        state.setProperty ("version", 1, nullptr);
        state.setProperty ("voice", voice.getFullPathName(), nullptr);
        state.setProperty ("language", "ja", nullptr);
        juce::MemoryBlock block;
        juce::MemoryOutputStream out (block, false);
        state.writeToStream (out);
        return block;
    }

    /** The test phrase: さ く ら, A4 B4 C5, a beat each from the song's start. */
    const char* testNotes = R"([ { "pitch": 69, "start": 0, "length": 1, "velocity": 100, "lyric": "さ" },
                                 { "pitch": 71, "start": 1, "length": 1, "velocity": 100, "lyric": "く" },
                                 { "pitch": 72, "start": 2, "length": 1, "velocity": 100, "lyric": "ら" } ])";

    /** A version 2 state (JSON), as a host hands it back. */
    juce::MemoryBlock stateWith (const juce::File& voice, const juce::String& notesJson = juce::String::fromUTF8 (testNotes),
                                 int version = 2, const juce::String& extra = {})
    {
        const auto json = "{ \"format\": \"Label Vocal\", \"version\": " + juce::String (version)
                        + ", \"voice\": " + juce::JSON::toString (voice.getFullPathName())
                        + ", \"language\": \"ja\", \"notes\": " + notesJson + extra + " }";
        return { json.toRawUTF8(), json.getNumBytesAsUTF8() };
    }

    /** A state as the host keeps it: JUCE's VST3 hosting wraps the plugin's own bytes in XML
        (VST3PluginState/IComponent, base64); Label's CLAP hosting keeps them as they are. */
    juce::MemoryBlock toHost (const juce::AudioPluginInstance& plugin, const juce::MemoryBlock& own)
    {
        if (plugin.getPluginDescription().pluginFormatName != "VST3")
            return own;

        juce::XmlElement xml ("VST3PluginState");
        xml.createNewChildElement ("IComponent")->addTextElement (own.toBase64Encoding());
        juce::MemoryBlock wrapped;
        juce::AudioProcessor::copyXmlToBinary (xml, wrapped);
        return wrapped;
    }

    juce::MemoryBlock fromHost (const juce::AudioPluginInstance& plugin, const juce::MemoryBlock& hosted)
    {
        if (plugin.getPluginDescription().pluginFormatName != "VST3")
            return hosted;

        juce::MemoryBlock own;
        if (auto xml = juce::AudioProcessor::getXmlFromBinary (hosted.getData(), (int) hosted.getSize()))
            if (auto* component = xml->getChildByName ("IComponent"))
                own.fromBase64Encoding (component->getAllSubText());
        return own;
    }

    /** The plugin's own saved state, parsed (version 2 and later are JSON). */
    juce::var saved (juce::AudioPluginInstance& plugin)
    {
        juce::MemoryBlock hosted;
        plugin.getStateInformation (hosted);
        const auto own = fromHost (plugin, hosted);
        return juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (own.getData()), (int) own.getSize()));
    }

    void restore (juce::AudioPluginInstance& plugin, const juce::MemoryBlock& own)
    {
        const auto hosted = toHost (plugin, own);
        plugin.setStateInformation (hosted.getData(), (int) hosted.getSize());
    }

    /** Plays `seconds` of the song from its start on another thread (as a host's audio or bounce
        thread would), keeping the message thread running meanwhile. */
    juce::AudioBuffer<float> play (juce::AudioPluginInstance& plugin, Transport& transport, double seconds, int timeoutMs = 120000)
    {
        const auto total = (int) (seconds * rate);
        juce::AudioBuffer<float> out (2, total);
        out.clear();
        std::atomic<bool> finished { false };

        std::thread audio ([&]
        {
            juce::AudioBuffer<float> block (2, blockSize);
            juce::MidiBuffer midi;

            for (int at = 0; at < total; at += blockSize)
            {
                const auto n = juce::jmin (blockSize, total - at);
                block.setSize (2, n, false, false, true);
                block.clear();
                transport.sample = at;
                plugin.processBlock (block, midi);

                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, at, block, ch, 0, n);
            }

            finished = true;
        });

        const auto done = waitFor ([&] { return finished.load(); }, timeoutMs);
        audio.join();
        REQUIRE (done);
        return out;
    }

    /** The largest difference between `a` from sample `fromA` and `b` from `fromB`, over `length`. */
    float largestDifference (const juce::AudioBuffer<float>& a, int fromA, const juce::AudioBuffer<float>& b, int fromB, int length)
    {
        REQUIRE (fromA + length <= a.getNumSamples());
        REQUIRE (fromB + length <= b.getNumSamples());
        float diff = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < length; ++i)
                diff = juce::jmax (diff, std::abs (a.getSample (ch, fromA + i) - b.getSample (ch, fromB + i)));
        return diff;
    }

    float peakBetween (const juce::AudioBuffer<float>& audio, double from, double to)
    {
        const auto first = juce::jlimit (0, audio.getNumSamples(), (int) (from * rate));
        const auto last = juce::jlimit (first, audio.getNumSamples(), (int) (to * rate));
        return last > first ? audio.getMagnitude (first, last - first) : 0.0f;
    }

    /** さ く ら sung a beat each from the song's start, and nothing after. */
    bool singsTestPhrase (const juce::AudioBuffer<float>& audio, double bpm)
    {
        const auto beat = 60.0 / bpm;
        bool ok = true;

        for (int i = 0; i < 3; ++i)
            ok = ok && peakBetween (audio, (i + 0.3) * beat, (i + 0.7) * beat) > 0.02f;

        return ok && peakBetween (audio, 3.3 * beat, 3.9 * beat) < 1.0e-4f;
    }

    /** Live: phrases render in the background and are silent until ready, so play the song from
        the start until the phrase is there (a host's user pressing play again). */
    void checkSingsLive (juce::AudioPluginFormat& format, const juce::File& file)
    {
        auto plugin = load (format, file);
        Transport transport;
        plugin->setPlayHead (&transport);
        plugin->prepareToPlay (rate, blockSize);

        restore (*plugin, stateWith (sharedTestVoicebank()));

        bool sang = false;
        for (int pass = 0; pass < 60 && ! sang; ++pass)
        {
            sang = singsTestPhrase (play (*plugin, transport, 2.0), transport.bpm);
            if (! sang)
                waitFor ([] { return false; }, 250);
        }

        CHECK (sang);

        // Its state comes back as it went in (the host saves it with its project).
        const auto state = saved (*plugin);
        CHECK (state["format"].toString() == "Label Vocal");
        CHECK ((int) state["version"] == 2);
        CHECK (state["voice"].toString() == sharedTestVoicebank().getFullPathName());
        CHECK (state["notes"].getArray()->size() == 3);
        CHECK (state["notes"][1]["lyric"].toString() == juce::String::fromUTF8 ("く"));

        plugin->releaseResources();
    }
}

TEST_CASE ("Label Vocal (VST3): sings the test phrase on the host's beats")
{
    const auto file = pluginFolder().getChildFile ("Label Vocal.vst3");
    if (! file.exists())
    {
        MESSAGE ("Label Vocal not built (configure with -DLABEL_BUILD_PLUGIN=ON): skipped");
        return;
    }

    juce::VST3PluginFormat format;
    checkSingsLive (format, file);
}

TEST_CASE ("Label Vocal (CLAP): sings the test phrase on the host's beats")
{
    const auto file = pluginFolder().getChildFile ("Label Vocal.clap");
    if (! file.exists())
    {
        MESSAGE ("Label Vocal not built (configure with -DLABEL_BUILD_PLUGIN=ON): skipped");
        return;
    }

    label::clap::ClapPluginFormat format;
    checkSingsLive (format, file);
}

TEST_CASE ("Label Vocal (VST3): a bounce waits for its phrases, at the host's tempo")
{
    const auto file = pluginFolder().getChildFile ("Label Vocal.vst3");
    if (! file.exists())
    {
        MESSAGE ("Label Vocal not built (configure with -DLABEL_BUILD_PLUGIN=ON): skipped");
        return;
    }

    juce::VST3PluginFormat format;
    auto plugin = load (format, file);
    Transport transport;
    transport.bpm = 90.0;
    plugin->setPlayHead (&transport);
    plugin->setNonRealtime (true);
    plugin->prepareToPlay (rate, blockSize);

    restore (*plugin, stateWith (sharedTestVoicebank()));

    // The first pass is complete: offline, a block waits for its phrase instead of playing silence.
    CHECK (singsTestPhrase (play (*plugin, transport, 3.0), transport.bpm));
    plugin->releaseResources();
}

namespace
{
    /** A VST3 instance set up to bounce (offline) at `bpm`, or nullptr when the plugin isn't built. */
    struct Bouncer
    {
        juce::VST3PluginFormat format;
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        Transport transport;

        explicit Bouncer (double bpm = 120.0)
        {
            const auto file = pluginFolder().getChildFile ("Label Vocal.vst3");
            if (! file.exists())
                return;

            plugin = load (format, file);
            transport.bpm = bpm;
            plugin->setPlayHead (&transport);
            plugin->setNonRealtime (true);
            plugin->prepareToPlay (rate, blockSize);
        }

        ~Bouncer()
        {
            if (plugin != nullptr)
                plugin->releaseResources();
        }

        juce::AudioBuffer<float> bounce (double seconds, int timeoutMs = 120000)    { return play (*plugin, transport, seconds, timeoutMs); }
    };
}

TEST_CASE ("Label Vocal: a new plugin sings nothing; its notes come from its state")
{
    Bouncer b;
    if (b.plugin == nullptr)
        return;

    // No voice, no notes: silence, and an empty score saved.
    auto audio = b.bounce (1.0);
    CHECK (audio.getMagnitude (0, audio.getNumSamples()) == 0.0f);
    auto state = saved (*b.plugin);
    CHECK ((int) state["version"] == 2);
    CHECK (state["notes"].getArray()->isEmpty());

    // Two notes, only on beats 2 and 3, with curves: it sings there and only there.
    restore (*b.plugin, stateWith (sharedTestVoicebank(),
                                   R"([ { "pitch": 69, "start": 1, "length": 1, "lyric": "ka" },
                                        { "pitch": 72, "start": 2, "length": 1, "lyric": "ra", "vibratoDepth": 0.5 } ])",
                                   2, R"(, "curves": { "volume": [1, -6, 3, -6] }, "expression": 0.5)"));
    audio = b.bounce (2.0);
    CHECK (peakBetween (audio, 0.0, 0.3) < 1.0e-4f);
    CHECK (peakBetween (audio, 0.65, 0.85) > 0.02f);
    CHECK (peakBetween (audio, 1.15, 1.35) > 0.02f);
    CHECK (peakBetween (audio, 1.75, 2.0) < 1.0e-3f);

    state = saved (*b.plugin);
    REQUIRE (state["notes"].getArray()->size() == 2);
    CHECK (state["notes"][0]["lyric"].toString() == "ka");
    CHECK ((float) state["notes"][1]["vibratoDepth"] == 0.5f);
    CHECK (state["curves"]["volume"].getArray()->size() == 4);
    CHECK ((float) state["expression"] == 0.5f);
}

TEST_CASE ("Label Vocal: a version 1 state (step 1) opens with the phrase it sang")
{
    Bouncer b;
    if (b.plugin == nullptr)
        return;

    restore (*b.plugin, stateVersion1 (sharedTestVoicebank()));
    CHECK (singsTestPhrase (b.bounce (2.0), 120.0));

    const auto state = saved (*b.plugin);
    CHECK ((int) state["version"] == 2);
    CHECK (state["voice"].toString() == sharedTestVoicebank().getFullPathName());
    REQUIRE (state["notes"].getArray()->size() == 3);
    CHECK (state["notes"][2]["lyric"].toString() == juce::String::fromUTF8 ("ら"));
}

TEST_CASE ("Label Vocal: a newer version's state keeps what this one doesn't know")
{
    Bouncer b;
    if (b.plugin == nullptr)
        return;

    restore (*b.plugin, stateWith (sharedTestVoicebank(), juce::String::fromUTF8 (testNotes), 9,
                                   R"(, "tracks": [ { "name": "harmony" } ], "future": 42)"));
    CHECK (singsTestPhrase (b.bounce (2.0), 120.0));

    const auto state = saved (*b.plugin);
    CHECK ((int) state["future"] == 42);
    CHECK (state["tracks"][0]["name"].toString() == "harmony");
    CHECK (state["notes"].getArray()->size() == 3);

    // Damaged or foreign data changes nothing.
    const juce::String junk ("{ \"format\": \"Someone Else\", \"version\": 1 }");
    restore (*b.plugin, { junk.toRawUTF8(), junk.getNumBytesAsUTF8() });
    restore (*b.plugin, { "garbage", 9 });
    CHECK ((int) saved (*b.plugin)["future"] == 42);
}

TEST_CASE ("Label Vocal: the voice's colour is part of its state")
{
    Bouncer b;
    if (b.plugin == nullptr)
        return;

    CHECK_FALSE (saved (*b.plugin).hasProperty ("speaker")); // none chosen
    restore (*b.plugin, stateWith (sharedTestVoicebank(), juce::String::fromUTF8 (testNotes), 2, R"(, "speaker": "embeds/power")"));
    CHECK (saved (*b.plugin)["speaker"].toString() == "embeds/power");
    restore (*b.plugin, stateWith (sharedTestVoicebank())); // and back to the first
    CHECK_FALSE (saved (*b.plugin).hasProperty ("speaker"));
}

TEST_CASE ("Label Vocal: saved and reopened, it renders exactly the same")
{
    juce::MemoryBlock hosted;
    juce::AudioBuffer<float> first;
    {
        Bouncer b (100.0);
        if (b.plugin == nullptr)
            return;

        restore (*b.plugin, stateWith (sharedTestVoicebank(), juce::String::fromUTF8 (testNotes), 2,
                                       R"(, "curves": { "pitch": [0, 0, 2, 150] })"));
        first = b.bounce (2.5);
        b.plugin->getStateInformation (hosted); // what the host writes into its project
    }

    Bouncer reopened (100.0);
    reopened.plugin->setStateInformation (hosted.getData(), (int) hosted.getSize());
    const auto second = reopened.bounce (2.5);

    REQUIRE (first.getNumSamples() == second.getNumSamples());
    CHECK (first.getMagnitude (0, first.getNumSamples()) > 0.02f);

    float diff = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < first.getNumSamples(); ++i)
            diff = juce::jmax (diff, std::abs (first.getSample (ch, i) - second.getSample (ch, i)));
    CHECK (diff == 0.0f);
}

// Opt-in, to hear the plugin with a real voice (Label ships none):
//   LABEL_DIAGNOSE_PLUGIN_VOICE=<voice folder> [LABEL_DIAGNOSE_PLUGIN_OUT=<folder>] LabelTests -tc="Label Vocal: a real voice*"
// writes label-vocal-vst3.wav and label-vocal-clap.wav (a bounce of the test phrase at 120 bpm).
// With LABEL_DIAGNOSE_PLUGIN_MIDI=<file.mid> (tools/demos/make-plugin-midi.mjs writes some), and
// optionally LABEL_DIAGNOSE_PLUGIN_BPM and LABEL_DIAGNOSE_PLUGIN_LANGUAGE (ja, en), it bounces that
// file's notes and lyrics through the VST3 instead, imported as the plugin imports a MIDI file,
// into <file name>.wav.
TEST_CASE ("Label Vocal: a real voice, bounced to WAV (opt-in)")
{
    const auto env = [] (const char* name, const juce::String& fallback = {}) { return juce::SystemStats::getEnvironmentVariable (name, fallback); };
    const auto voice = env ("LABEL_DIAGNOSE_PLUGIN_VOICE");
    if (voice.isEmpty() || ! pluginFolder().isDirectory())
        return;

    auto outDir = juce::File (env ("LABEL_DIAGNOSE_PLUGIN_OUT", juce::File::getSpecialLocation (juce::File::tempDirectory).getFullPathName()));
    outDir.createDirectory();

    const auto write = [&] (const juce::AudioBuffer<float>& audio, const juce::String& fileName)
    {
        const auto file = outDir.getChildFile (fileName);
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        REQUIRE (stream != nullptr);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        MESSAGE ("wrote " << file.getFullPathName() << ", peak " << audio.getMagnitude (0, audio.getNumSamples()));
    };

    if (const auto midiPath = env ("LABEL_DIAGNOSE_PLUGIN_MIDI"); midiPath.isNotEmpty())
    {
        const juce::File midiFile (midiPath);
        juce::FileInputStream in (midiFile);
        juce::MidiFile midi;
        REQUIRE (in.openedOk());
        REQUIRE (midi.readFrom (in));
        juce::String error;
        const auto score = vocal::readMidiFile (midi, error);
        REQUIRE_MESSAGE (error.isEmpty(), error);

        juce::DynamicObject::Ptr state = new juce::DynamicObject();
        state->setProperty ("format", "Label Vocal");
        state->setProperty ("version", 2);
        state->setProperty ("voice", voice);
        state->setProperty ("language", env ("LABEL_DIAGNOSE_PLUGIN_LANGUAGE", "ja"));
        vocal::writeJson (score, *state);
        const auto json = juce::JSON::toString (juce::var (state.get()));

        Bouncer b (env ("LABEL_DIAGNOSE_PLUGIN_BPM", "120").getDoubleValue());
        REQUIRE (b.plugin != nullptr);
        restore (*b.plugin, { json.toRawUTF8(), json.getNumBytesAsUTF8() });
        // A whole song with a large voice can take minutes in a Debug build: the plugin waits as long as phrases keep finishing.
        write (b.bounce (score.notes.back().end() * 60.0 / b.transport.bpm + 1.5, 30 * 60 * 1000), midiFile.getFileNameWithoutExtension() + ".wav");
        return;
    }

    juce::VST3PluginFormat vst3;
    label::clap::ClapPluginFormat clap;
    const std::pair<juce::AudioPluginFormat*, const char*> formats[] { { &vst3, "vst3" }, { &clap, "clap" } };

    for (const auto& [format, name] : formats)
    {
        auto plugin = load (*format, pluginFolder().getChildFile (juce::String ("Label Vocal.") + name));
        Transport transport;
        plugin->setPlayHead (&transport);
        plugin->setNonRealtime (true);
        plugin->prepareToPlay (rate, blockSize);
        restore (*plugin, stateWith (juce::File (voice)));

        // Both bounce complete on the first pass (Label's CLAP hosting passes on the render mode).
        write (play (*plugin, transport, 2.5), juce::String ("label-vocal-") + name + ".wav");
        plugin->releaseResources();
    }
}

//==============================================================================
// Step 3: in time with the host (tempo changes, loops, jumps), and Label telling plugins it bounces.

TEST_CASE ("Label Vocal: follows the host's tempo change, and keeps the tempo it heard")
{
    // さ く ら on beats 4, 5 and 6, after the host's tempo drops from 120 to 60 bpm at beat 4.
    const auto notes = R"([ { "pitch": 69, "start": 4, "length": 1, "lyric": "sa" },
                            { "pitch": 71, "start": 5, "length": 1, "lyric": "ku" },
                            { "pitch": 72, "start": 6, "length": 1, "lyric": "ra" } ])";

    // The same notes at 60 bpm all along: the reference.
    juce::AudioBuffer<float> steady;
    {
        Bouncer b (60.0);
        if (b.plugin == nullptr)
            return;

        restore (*b.plugin, stateWith (sharedTestVoicebank(), notes));
        steady = b.bounce (8.0);
    }

    Bouncer b;
    b.transport.changeBeat = 4.0;
    b.transport.changeBpm = 60.0;
    restore (*b.plugin, stateWith (sharedTestVoicebank(), notes));
    const auto changed = b.bounce (6.0);

    // Beat 4 is at 2 s now (4 s at 60 bpm all along), then a beat a second: sung on the beats
    // the first time through (a bounce), not where 120 bpm would put them.
    for (int i = 0; i < 3; ++i)
        CHECK (peakBetween (changed, 2.0 + i + 0.3, 2.0 + i + 0.7) > 0.02f);
    CHECK (peakBetween (changed, 5.3, 5.9) < 1.0e-4f);

    // And the same audio as the steady song, from the first block that heard the new tempo
    // (the block that crosses beat 4 plays at the tempo it started with, as in any host).
    const auto heard = (int) std::ceil (2.0 * rate / blockSize) * blockSize;
    CHECK (largestDifference (changed, heard, steady, heard + (int) (2.0 * rate), (int) (3.5 * rate)) < 1.0e-3f);

    // The tempo it heard is saved with its state (placed straight away when the song reopens).
    const auto state = saved (*b.plugin);
    const auto* tempo = state["tempo"].getArray();
    REQUIRE (tempo != nullptr);
    REQUIRE (tempo->size() == 4);
    CHECK ((double) (*tempo)[0] == 0.0);
    CHECK ((double) (*tempo)[1] == 120.0);
    CHECK ((double) (*tempo)[2] == 4.0);    // on the beat, though heard a few samples later
    CHECK ((double) (*tempo)[3] == 60.0);
}

TEST_CASE ("Label Vocal: a loop that ends inside a block wraps there; a jump plays from where it lands")
{
    Bouncer reference;
    if (reference.plugin == nullptr)
        return;

    restore (*reference.plugin, stateWith (sharedTestVoicebank()));
    const auto straight = reference.bounce (2.0);   // さ く ら from the start, 120 bpm
    REQUIRE (singsTestPhrase (straight, 120.0));

    SUBCASE ("loop")
    {
        // Beats 0 to 1.5 (0.75 s, 36000 samples: not a whole number of 512-sample blocks), so
        // the loop ends half way through く and inside a block.
        Bouncer b;
        b.transport.loopStart = 0.0;
        b.transport.loopEnd = 1.5;
        restore (*b.plugin, stateWith (sharedTestVoicebank()));
        const auto looped = b.bounce (2.5);

        const auto pass = (int) (0.75 * rate);
        REQUIRE (pass % blockSize != 0);
        for (int p = 0; p < 3; ++p)
            CHECK (largestDifference (looped, p * pass, straight, 0, pass) < 1.0e-3f);
    }

    SUBCASE ("jump")
    {
        // Playing from beat 1 (く); about half a second in the user clicks beat 0 (さ), about a
        // second in beat 2 (ら). Hosts jump between blocks.
        const auto first = 47 * blockSize, second = 94 * blockSize;
        Bouncer b;
        b.transport.jumps = { { 0, 1.0 }, { first, 0.0 }, { second, 2.0 } };
        restore (*b.plugin, stateWith (sharedTestVoicebank()));
        const auto jumped = b.bounce (1.5);

        const auto beat = (int) (0.5 * rate);
        CHECK (largestDifference (jumped, 0, straight, beat, first) < 1.0e-3f);
        CHECK (largestDifference (jumped, first, straight, 0, second - first) < 1.0e-3f);
        CHECK (largestDifference (jumped, second, straight, 2 * beat, jumped.getNumSamples() - second) < 1.0e-3f);
    }
}

namespace
{
    /** Bounces the test phrase from a plugin as Label would host it, on another thread while the
        message thread runs (as Tracktion's render does): told it's offline, then prepared. The
        first pass must be complete: rendered ahead, not what was ready. */
    void checkBouncesFirstTime (juce::AudioPluginInstance& plugin, bool tellFromRenderThread)
    {
        Transport transport;
        plugin.setPlayHead (&transport);
        restore (plugin, stateWith (sharedTestVoicebank()));

        if (tellFromRenderThread)
        {
            std::atomic<bool> told { false };
            std::thread render ([&] { plugin.setNonRealtime (true); told = true; });
            const auto done = waitFor ([&] { return told.load(); }, 20000);
            render.join();
            REQUIRE (done);
        }
        else
        {
            plugin.setNonRealtime (true);
        }

        plugin.prepareToPlay (rate, blockSize);

        // A plugin in a helper is played one block behind (its latency); the phrase is checked
        // in windows far wider than that.
        CHECK (plugin.getLatencySamples() <= blockSize);
        CHECK (singsTestPhrase (play (plugin, transport, 3.0), transport.bpm));

        // Back to live.
        plugin.setNonRealtime (false);
        plugin.releaseResources();
    }

    std::unique_ptr<juce::AudioPluginInstance> inHelper (juce::AudioPluginFormat& format, const juce::File& file)
    {
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, file.getFullPathName());
        REQUIRE (found.size() == 1);

        juce::String error;
        auto plugin = isolation::IsolatedPlugin::create (*found[0], rate, blockSize, error);
        REQUIRE_MESSAGE (plugin != nullptr, error);
        return plugin;
    }
}

#if JUCE_MAC
namespace
{
    /** How many native views whose class (or one it derives from) has a name starting with `name`
        sit inside a native view, at any depth. (Objective-C's C functions, so this file stays
        plain C++.) */
    int viewsInside (id view, const juce::String& name)
    {
        const auto subviews = reinterpret_cast<id (*) (id, SEL)> (objc_msgSend) (view, sel_registerName ("subviews"));
        const auto count = reinterpret_cast<unsigned long (*) (id, SEL)> (objc_msgSend) (subviews, sel_registerName ("count"));
        int found = 0;

        for (unsigned long i = 0; i < count; ++i)
        {
            const auto child = reinterpret_cast<id (*) (id, SEL, unsigned long)> (objc_msgSend) (subviews, sel_registerName ("objectAtIndex:"), i);

            for (auto type = object_getClass (child); type != nullptr; type = class_getSuperclass (type))
            {
                if (juce::String (class_getName (type)).startsWith (name))
                {
                    ++found;
                    break;
                }
            }

            found += viewsInside (child, name);
        }

        return found;
    }
}

TEST_CASE ("macOS: Label Vocal's CLAP window shows its editor, also after JUCE replaces the native window")
{
    const auto file = pluginFolder().getChildFile ("Label Vocal.clap");

    if (! file.exists())
    {
        MESSAGE ("skipped: built without LABEL_BUILD_PLUGIN");
        return;
    }

    label::clap::ClapPluginFormat format;
    auto plugin = load (format, file);
    REQUIRE (plugin->hasEditor());

    {
        // As the helper opens it (isolation/HostMain.cpp, EditorWindow): making the window resizable
        // gives it a new native window, after the plugin was put into the first one.
        juce::DocumentWindow window ("Label Vocal", juce::Colours::black, juce::DocumentWindow::closeButton);
        window.setUsingNativeTitleBar (true);
        window.setContentOwned (plugin->createEditorIfNeeded(), true);
        window.setResizable (true, false);
        window.setVisible (true);

        REQUIRE (window.getPeer() != nullptr);
        const auto native = static_cast<id> (window.getPeer()->getNativeHandle());
        CHECK (viewsInside (native, "JUCEView") == 1);   // a plugin built with JUCE draws in one of its own
        CHECK (viewsInside (native, "WKWebView") == 1);  // the editor itself, not "needs WebView2"
    }
}
#endif

TEST_CASE ("Label as a host tells a CLAP plugin it is bouncing (CLAP's render extension)")
{
    const auto file = pluginFolder().getChildFile ("Label Vocal.clap");
    if (! file.exists())
        return;

    label::clap::ClapPluginFormat format;

    SUBCASE ("told on the message thread")      { checkBouncesFirstTime (*load (format, file), false); }
    SUBCASE ("told from the render thread")     { checkBouncesFirstTime (*load (format, file), true); }
}

TEST_CASE ("Label as a host tells a plugin in a helper it is bouncing (the helper's offline flag)")
{
    if (! pluginFolder().isDirectory())
        return;

    SUBCASE ("VST3")
    {
        juce::VST3PluginFormat format;
        checkBouncesFirstTime (*inHelper (format, pluginFolder().getChildFile ("Label Vocal.vst3")), true);
    }

    SUBCASE ("CLAP")
    {
        label::clap::ClapPluginFormat format;
        checkBouncesFirstTime (*inHelper (format, pluginFolder().getChildFile ("Label Vocal.clap")), true);
    }
}
