// "Label Vocal", the vocal engine as a plugin (M7, docs/plan-m7.md), loaded the way another DAW
// loads it: its VST3 through JUCE's VST3 hosting, its CLAP through Label's (engine/clap). The
// plugin files are copied next to LabelTests into LabelVocal/ when the build has
// LABEL_BUILD_PLUGIN=ON; without them these tests say so and pass.
#include "TestHelpers.h"
#include "TestVoice.h"
#include "clap/ClapFormat.h"

#include <thread>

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

    /** A host's transport: playing from the song's start at a fixed tempo. */
    struct Transport final : juce::AudioPlayHead
    {
        double bpm = 120.0;
        std::int64_t sample = 0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (true);
            info.setBpm (bpm);
            info.setTimeInSamples (sample);
            info.setPpqPosition ((double) sample / rate * bpm / 60.0);
            info.setTimeSignature (TimeSignature { 4, 4 });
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

    /** The plugin's saved state, as a host would hand it back: version 1 with a voice. */
    juce::MemoryBlock stateWithVoice (const juce::File& voice)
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

    void restore (juce::AudioPluginInstance& plugin, const juce::MemoryBlock& own)
    {
        const auto hosted = toHost (plugin, own);
        plugin.setStateInformation (hosted.getData(), (int) hosted.getSize());
    }

    /** Plays `seconds` of the song from its start on another thread (as a host's audio or bounce
        thread would), keeping the message thread running meanwhile. */
    juce::AudioBuffer<float> play (juce::AudioPluginInstance& plugin, Transport& transport, double seconds)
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

        const auto done = waitFor ([&] { return finished.load(); }, 120000);
        audio.join();
        REQUIRE (done);
        return out;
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

        restore (*plugin, stateWithVoice (sharedTestVoicebank()));

        bool sang = false;
        for (int pass = 0; pass < 60 && ! sang; ++pass)
        {
            sang = singsTestPhrase (play (*plugin, transport, 2.0), transport.bpm);
            if (! sang)
                waitFor ([] { return false; }, 250);
        }

        CHECK (sang);

        // Its state comes back as it went in (the host saves it with its project).
        juce::MemoryBlock hosted;
        plugin->getStateInformation (hosted);
        const auto saved = fromHost (*plugin, hosted);
        const auto tree = juce::ValueTree::readFromData (saved.getData(), saved.getSize());
        CHECK (tree.hasType ("LabelVocal"));
        CHECK ((int) tree["version"] == 1);
        CHECK (tree["voice"].toString() == sharedTestVoicebank().getFullPathName());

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

    restore (*plugin, stateWithVoice (sharedTestVoicebank()));

    // The first pass is complete: offline, a block waits for its phrase instead of playing silence.
    CHECK (singsTestPhrase (play (*plugin, transport, 3.0), transport.bpm));
    plugin->releaseResources();
}

// Opt-in, to hear the plugin with a real voice (Label ships none):
//   LABEL_DIAGNOSE_PLUGIN_VOICE=<voice folder> [LABEL_DIAGNOSE_PLUGIN_OUT=<folder>] LabelTests -tc="Label Vocal: a real voice*"
// writes label-vocal-vst3.wav and label-vocal-clap.wav (a bounce of the test phrase at 120 bpm).
TEST_CASE ("Label Vocal: a real voice, bounced to WAV (opt-in)")
{
    const auto voice = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_PLUGIN_VOICE", {});
    if (voice.isEmpty() || ! pluginFolder().isDirectory())
        return;

    auto outDir = juce::File (juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_PLUGIN_OUT",
                                  juce::File::getSpecialLocation (juce::File::tempDirectory).getFullPathName()));
    outDir.createDirectory();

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
        restore (*plugin, stateWithVoice (juce::File (voice)));

        // CLAP in Label's hosting isn't told about bounces yet, so play until the phrase is there.
        juce::AudioBuffer<float> audio;
        for (int pass = 0; pass < 120; ++pass)
        {
            audio = play (*plugin, transport, 2.5);
            if (peakBetween (audio, 0.15, 1.35) > 0.02f)
                break;
            waitFor ([] { return false; }, 250);
        }

        const auto file = outDir.getChildFile (juce::String ("label-vocal-") + name + ".wav");
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        REQUIRE (stream != nullptr);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        MESSAGE ("wrote " << file.getFullPathName() << ", peak " << audio.getMagnitude (0, audio.getNumSamples()));
        plugin->releaseResources();
    }
}
