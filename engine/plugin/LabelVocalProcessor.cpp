#include "plugin/LabelVocalProcessor.h"
#include "plugin/LabelVocalEditor.h"
#include "vocal/english/English.h"

namespace label::plugin
{

namespace
{
    const char* formatName = "Label Vocal";

    /** The longest a bounce waits for one block's phrases (a DiffSinger phrase at full quality
        takes seconds; a helper that hangs is given up on by the voice host itself). */
    constexpr int offlineWaitMs = 60000;

    juce::String languageOf (const juce::var& v)
    {
        return v.toString() == "en" ? "en" : "ja";
    }

    juce::File folderOf (const juce::var& v)
    {
        const auto path = v.toString();
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    }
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

    // Notes not yet placed at this tempo (a new plugin, or the tempo changed): place them on the
    // message thread. Asking again while it's pending costs nothing.
    const auto bpm = position->getBpm().orFallback (120.0);
    if (bpm > 0)
    {
        hostBpm = bpm;
        if (bpm != scoredBpm.load())
            triggerAsyncUpdate();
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

    // Waited the longest once already for this score: play what is ready rather than wait that
    // long again on every block (a stuck render would make a bounce take hours).
    if (gaveUp.load())
        return;

    const auto giveUp = juce::Time::getMillisecondCounter() + (juce::uint32) offlineWaitMs;

    while (scoredBpm.load() != bpm && juce::Time::getMillisecondCounter() < giveUp)
        juce::Thread::sleep (2);

    const auto left = (int) (giveUp - juce::jmin (giveUp, juce::Time::getMillisecondCounter()));
    if (scoredBpm.load() != bpm || ! renderer.waitUntilReady (left))
        gaveUp = true;
}

void LabelVocalProcessor::handleAsyncUpdate()
{
    updateScore();
}

vocal::Score LabelVocalProcessor::testPhrase()
{
    const char* lyrics[] { "さ", "く", "ら" };
    const int pitches[] { 69, 71, 72 };

    vocal::Score score;
    for (int i = 0; i < 3; ++i)
    {
        vocal::ScoreNote n;
        n.start = i;
        n.length = 1;
        n.pitch = pitches[i];
        n.lyric = juce::String::fromUTF8 (lyrics[i]);
        score.notes.push_back (n);
    }

    return score;
}

void LabelVocalProcessor::updateScore()
{
    JUCE_ASSERT_MESSAGE_THREAD
    const auto bpm = hostBpm.load();
    const auto [folder, language, score] = [this]
    {
        const juce::ScopedLock sl (stateLock);
        return std::tuple (state.voice, state.language, state.score);
    }();

    std::shared_ptr<const vocal::PhraseSinger> singer;
    auto notes = vocal::notesInSeconds (score, bpm);
    voiceProblem = {};

    if (folder != juce::File())
    {
        juce::String error;

        if (! folder.isDirectory())
        {
            error = "The voice's folder isn't there: " + folder.getFullPathName();
        }
        else if (engine->isDiffSinger (folder))
        {
            // As a vocal track in Label (vocals::updateRenderer): lyrics go to the voice as they
            // are, it has a dictionary per language.
            if (auto voice = engine->getDiffSingerVoice (folder, language, error))
            {
                try
                {
                    const auto vocoders = engine->getVocodersFolder();
                    const auto vocoder = vocal::diffsinger::findVocoder (*voice, vocoders);

                    if (const auto why = vocal::diffsinger::mismatch (*voice, vocoder); ! why.empty())
                        error = juce::String::fromUTF8 (why.c_str());
                    else
                        singer = vocal::singDiffSinger (*engine, { folder, language, vocoders });
                }
                catch (const std::exception& e)
                {
                    error = juce::String::fromUTF8 (e.what());
                }
            }
        }
        else if (auto bank = engine->getVoicebank (folder, error))
        {
            // English lyrics are sung with the bank's Japanese sounds.
            if (language == "en")
                notes = vocal::english::toJapanese (std::move (notes), *bank);

            singer = vocal::singUtau (std::move (bank), engine->getAnalysis());
        }

        voiceProblem = error;
    }

    renderer.setScore (std::move (singer), std::move (notes), vocal::expressionInSeconds (score, bpm), vocal::RenderQuality::full);
    scoredBpm = bpm;
    gaveUp = false; // a new score: worth waiting for again
}

void LabelVocalProcessor::changed()
{
    updateScore();
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); // the host's project is now unsaved

    if (onChange != nullptr)
        onChange();
}

//==============================================================================
juce::File LabelVocalProcessor::getVoiceFolder() const
{
    const juce::ScopedLock sl (stateLock);
    return state.voice;
}

void LabelVocalProcessor::setVoiceFolder (const juce::File& folder)
{
    JUCE_ASSERT_MESSAGE_THREAD
    {
        const juce::ScopedLock sl (stateLock);
        if (folder == state.voice)
            return;
        state.voice = folder;
    }

    changed();
}

juce::String LabelVocalProcessor::getLanguage() const
{
    const juce::ScopedLock sl (stateLock);
    return state.language;
}

void LabelVocalProcessor::setLanguage (const juce::String& language)
{
    JUCE_ASSERT_MESSAGE_THREAD
    {
        const juce::ScopedLock sl (stateLock);
        if (languageOf (language) == state.language)
            return;
        state.language = languageOf (language);
    }

    changed();
}

vocal::Score LabelVocalProcessor::getScore() const
{
    const juce::ScopedLock sl (stateLock);
    return state.score;
}

void LabelVocalProcessor::setScore (vocal::Score score)
{
    JUCE_ASSERT_MESSAGE_THREAD
    score = vocal::tidied (std::move (score));
    {
        const juce::ScopedLock sl (stateLock);
        if (score == state.score)
            return;
        state.score = std::move (score);
    }

    changed();
}

juce::String LabelVocalProcessor::importMidiFile (const juce::File& file)
{
    JUCE_ASSERT_MESSAGE_THREAD
    juce::FileInputStream in (file);
    juce::MidiFile midi;

    if (! in.openedOk() || ! midi.readFrom (in))
        return "Couldn't read " + file.getFileName() + " as a MIDI file.";

    juce::String error;
    auto imported = vocal::readMidiFile (midi, error);
    if (error.isNotEmpty())
        return error;

    // The notes are the file's; the drawn curves and auto-pitch strength stay.
    auto score = getScore();
    score.notes = std::move (imported.notes);
    setScore (std::move (score));
    return {};
}

void LabelVocalProcessor::setLyrics (const juce::String& text)
{
    auto score = getScore();
    vocal::applyLyrics (score, text, getLanguage());
    setScore (std::move (score));
}

//==============================================================================
juce::AudioProcessorEditor* LabelVocalProcessor::createEditor()
{
    return new LabelVocalEditor (*this);
}

void LabelVocalProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const juce::ScopedLock sl (stateLock);

    // Start from what was read, so properties a newer version wrote survive.
    auto* object = new juce::DynamicObject();
    if (auto* kept = state.kept.getDynamicObject())
        for (const auto& [name, value] : kept->getProperties())
            object->setProperty (name, value);

    object->setProperty ("format", formatName);
    object->setProperty ("version", stateVersion);
    object->setProperty ("voice", state.voice.getFullPathName());
    object->setProperty ("language", state.language);
    vocal::writeJson (state.score, *object);

    const auto json = juce::JSON::toString (juce::var (object), true);
    destination.replaceAll (json.toRawUTF8(), json.getNumBytesAsUTF8());
}

std::optional<LabelVocalProcessor::State> LabelVocalProcessor::parseState (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return std::nullopt;

    const auto* bytes = static_cast<const char*> (data);

    // Version 2 and later: JSON.
    if (bytes[0] == '{')
    {
        // Up to its closing brace: a wrapper or host may keep bytes of its own after it.
        const auto text = juce::String::fromUTF8 (bytes, sizeInBytes).upToLastOccurrenceOf ("}", true, false);
        const auto parsed = juce::JSON::parse (text);
        if (! parsed.isObject() || parsed["format"].toString() != formatName)
            return std::nullopt;

        State s;
        s.version = (int) parsed["version"];
        s.voice = folderOf (parsed["voice"]);
        s.language = languageOf (parsed["language"]);
        s.score = vocal::readJson (parsed);
        s.kept = parsed;
        return s;
    }

    // Version 1: a ValueTree with the voice and language; it sang the test phrase.
    const auto tree = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! tree.hasType ("LabelVocal"))
        return std::nullopt; // not ours (or damaged)

    State s;
    s.version = 1;
    s.voice = folderOf (tree.getProperty ("voice"));
    s.language = languageOf (tree.getProperty ("language"));
    s.score = testPhrase();
    return s;
}

void LabelVocalProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto parsed = parseState (data, sizeInBytes);
    if (! parsed)
        return; // not ours (or damaged): keep what we have

    // Hosts restore state on the message thread, but not all of them, and not always.
    if (juce::MessageManager::existsAndIsCurrentThread())
        applyState (std::move (*parsed));
    else
        juce::MessageManager::callAsync ([s = std::move (*parsed), weak = juce::WeakReference<LabelVocalProcessor> (this)]
        {
            if (weak != nullptr)
                weak->applyState (s);
        });
}

void LabelVocalProcessor::applyState (State s)
{
    JUCE_ASSERT_MESSAGE_THREAD
    newerVersion = s.version > stateVersion ? s.version : 0;
    {
        const juce::ScopedLock sl (stateLock);
        state = std::move (s);
    }

    updateScore();

    if (onChange != nullptr)
        onChange();
}

} // namespace label::plugin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new label::plugin::LabelVocalProcessor();
}
