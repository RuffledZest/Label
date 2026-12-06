#include "plugin/LabelVocalProcessor.h"
#include "plugin/LabelVocalEditor.h"

namespace label::plugin
{

namespace
{
    const juce::Identifier stateType ("LabelVocal");
    const juce::Identifier versionProperty ("version");
    const juce::Identifier voiceProperty ("voice");
    const juce::Identifier languageProperty ("language");

    /** The longest a bounce waits for one block's phrases (a DiffSinger phrase at full quality
        takes seconds; a helper that hangs is given up on by the voice host itself). */
    constexpr int offlineWaitMs = 60000;
}

LabelVocalProcessor::LabelVocalProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
}

LabelVocalProcessor::~LabelVocalProcessor()
{
    cancelPendingUpdate();
}

void LabelVocalProcessor::prepareToPlay (double rate, int)
{
    sampleRate = rate;
}

bool LabelVocalProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void LabelVocalProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Audio thread: no allocation, no locks, no file I/O (CLAUDE.md). The one exception is a
    // bounce (offline), which waits for its phrases.
    juce::ScopedNoDenormals noDenormals;
    midi.clear(); // notes come from the plugin's own editor, not the host's MIDI
    buffer.clear();

    auto* host = getPlayHead();
    if (host == nullptr)
        return;

    const auto position = host->getPosition();
    if (! position)
        return;

    const auto bpm = position->getBpm().orFallback (120.0);
    if (bpm > 0 && bpm != hostBpm.load())
    {
        hostBpm = bpm;
        triggerAsyncUpdate(); // re-place the notes (message thread)
    }

    const auto ppq = position->getPpqPosition();
    if (! position->getIsPlaying() || ! ppq || bpm <= 0)
        return;

    if (isNonRealtime())
        waitForPhrases (bpm);

    renderer.render (*ppq * 60.0 / bpm, sampleRate.load(), buffer, 0, buffer.getNumSamples());
}

void LabelVocalProcessor::waitForPhrases (double bpm) noexcept
{
    // Phrases are published on the message thread, so a host that bounces on it would wait for
    // nothing (and freeze): there it plays what is ready, as live.
    if (juce::MessageManager::existsAndIsCurrentThread())
        return;

    const auto giveUp = juce::Time::getMillisecondCounter() + (juce::uint32) offlineWaitMs;

    while (scoredBpm.load() != bpm && juce::Time::getMillisecondCounter() < giveUp)
        juce::Thread::sleep (2);

    const auto left = (int) (giveUp - juce::jmin (giveUp, juce::Time::getMillisecondCounter()));
    renderer.waitUntilReady (left);
}

void LabelVocalProcessor::handleAsyncUpdate()
{
    updateScore();
}

std::vector<vocal::VocalNote> LabelVocalProcessor::testPhrase (double bpm)
{
    const char* lyrics[] { "さ", "く", "ら" };
    const int pitches[] { 69, 71, 72 };
    const auto beat = 60.0 / bpm;

    std::vector<vocal::VocalNote> notes;
    for (int i = 0; i < 3; ++i)
    {
        vocal::VocalNote n;
        n.start = i * beat;
        n.end = (i + 1) * beat;
        n.pitch = pitches[i];
        n.lyric = juce::String::fromUTF8 (lyrics[i]);
        n.source = i;
        notes.push_back (n);
    }

    return notes;
}

void LabelVocalProcessor::updateScore()
{
    JUCE_ASSERT_MESSAGE_THREAD
    const auto bpm = hostBpm.load();
    std::shared_ptr<const vocal::PhraseSinger> singer;
    voiceProblem = {};

    if (voiceFolder != juce::File())
    {
        if (! voiceFolder.isDirectory())
        {
            voiceProblem = "The voice's folder isn't there: " + voiceFolder.getFullPathName();
        }
        else if (engine->isDiffSinger (voiceFolder))
        {
            juce::String error;
            if (engine->getDiffSingerVoice (voiceFolder, language, error) != nullptr)
                singer = vocal::singDiffSinger (*engine, { voiceFolder, language, engine->getVocodersFolder() });
            else
                voiceProblem = error;
        }
        else
        {
            juce::String error;
            if (auto bank = engine->getVoicebank (voiceFolder, error))
                singer = vocal::singUtau (std::move (bank), engine->getAnalysis());
            else
                voiceProblem = error;
        }
    }

    renderer.setScore (std::move (singer), testPhrase (bpm), {}, vocal::RenderQuality::full);
    scoredBpm = bpm;
}

void LabelVocalProcessor::setVoiceFolder (const juce::File& folder)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (folder == voiceFolder)
        return;

    voiceFolder = folder;
    updateScore();
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

juce::AudioProcessorEditor* LabelVocalProcessor::createEditor()
{
    return new LabelVocalEditor (*this);
}

void LabelVocalProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    juce::ValueTree state (stateType);
    state.setProperty (versionProperty, stateVersion, nullptr);
    state.setProperty (voiceProperty, voiceFolder.getFullPathName(), nullptr);
    state.setProperty (languageProperty, language, nullptr);
    juce::MemoryOutputStream out (destination, false);
    state.writeToStream (out);
}

void LabelVocalProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto state = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! state.hasType (stateType))
        return; // not ours (or damaged): keep what we have

    // A version above stateVersion comes from a newer Label: what this one knows is read, the
    // rest is left alone. Migrations from older versions go here when the format changes.
    const auto path = state.getProperty (voiceProperty).toString();
    const auto folder = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    const auto lang = state.getProperty (languageProperty).toString() == "en" ? "en" : "ja";

    const auto apply = [this, folder, lang]
    {
        voiceFolder = folder;
        language = lang;
        updateScore();
    };

    // Hosts restore state on the message thread, but not all of them, and not always.
    if (juce::MessageManager::existsAndIsCurrentThread())
        apply();
    else
        juce::MessageManager::callAsync ([apply, weak = juce::WeakReference<LabelVocalProcessor> (this)]
        {
            if (weak != nullptr)
                apply();
        });
}

} // namespace label::plugin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new label::plugin::LabelVocalProcessor();
}
