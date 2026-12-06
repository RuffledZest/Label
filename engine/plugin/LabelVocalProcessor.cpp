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

    /** "tempo": [beat, bpm, beat, bpm, ...], the changes as heard from the host. */
    juce::var tempoJson (const vocal::TempoMap& tempo)
    {
        juce::Array<juce::var> flat;
        for (const auto& c : tempo.getChanges())
        {
            flat.add (c.beat);
            flat.add (c.bpm);
        }
        return flat;
    }

    vocal::TempoMap tempoFromJson (const juce::var& v)
    {
        std::vector<vocal::TempoMap::Change> changes;
        if (const auto* flat = v.getArray())
            for (int i = 0; i + 1 < flat->size(); i += 2)
            {
                const auto& beat = flat->getReference (i);
                const auto& bpm = flat->getReference (i + 1);
                if ((beat.isDouble() || beat.isInt() || beat.isInt64()) && (bpm.isDouble() || bpm.isInt() || bpm.isInt64()))
                    changes.push_back ({ (double) beat, (double) bpm });
            }

        return vocal::TempoMap::fromChanges (std::move (changes));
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

    const auto bpm = position->getBpm().orFallback (120.0);
    if (! (bpm > 0))
        return;

    listenToTempo (*position, bpm, buffer.getNumSamples());

    if (! position->getIsPlaying() || ! position->getPpqPosition())
        return;

    if (isNonRealtime())
        waitForPhrases (heardCount.load());

    play (*position, bpm, buffer);
}

const LabelVocalProcessor::Placement* LabelVocalProcessor::claimPlacement() noexcept
{
    // Mark it in use, then check it is still the current one, so a swap in between can't
    // delete it under us.
    const Placement* p = nullptr;
    do
    {
        p = placement.load();
        placementInUse.store (p);
    }
    while (p != placement.load());

    return p;
}

void LabelVocalProcessor::listenToTempo (const juce::AudioPlayHead::PositionInfo& position, double bpm, int numSamples) noexcept
{
    const auto ppq = position.getPpqPosition();
    const auto playing = position.getIsPlaying() && ppq.hasValue();

    // Straight after the block before (not a jump, a loop wrap or the start of playback), and
    // whether the host's tempo changed since that block. The block before ends where its tempo
    // says, unless the tempo changed inside it: then this block starts a little off that.
    const auto expected = previousEnd - previousBeat;
    const auto advance = playing ? *ppq - previousBeat : 0.0;
    const auto contiguous = playing && previousPlayed && expected > 0
                         && advance > 0.25 * expected - 1.0e-6 && advance < 4.0 * expected + 1.0e-6;
    const auto changedSinceBefore = contiguous && std::abs (bpm - previousBpm) > vocal::TempoMap::bpmTolerance;
    const auto before = previousBeat;

    previousPlayed = playing;
    previousBpm = bpm;
    if (playing)
    {
        previousBeat = *ppq;
        previousEnd = *ppq + numSamples / sampleRate.load() * bpm / 60.0;
    }

    const auto* placed = claimPlacement();
    std::optional<Heard> news;

    if (placed == nullptr)
    {
        // Nothing placed yet: place now, at this tempo unless the plugin's state has a map.
        news = Heard { 0.0, bpm, true };
    }
    else if (playing)
    {
        if (placed->tempo.agrees (*ppq, bpm))
            news.reset();
        else if (changedSinceBefore)
            news = Heard { vocal::TempoMap::likelyChangeBeat (before, *ppq), bpm };  // the host changed tempo between blocks
        else if (placed->tempo.isConstant())
            news = Heard { 0.0, bpm };  // a song with one tempo, just not the one placed with
        else
            news = Heard { contiguous ? vocal::TempoMap::likelyChangeBeat (before, *ppq) : *ppq, bpm };
    }
    else if (placed->tempo.isConstant() && ! placed->tempo.agrees (0.0, bpm))
    {
        news = Heard { 0.0, bpm };  // stopped, in a song with one tempo: the user changed it
    }

    const auto waiting = placedCount.load() < heardCount.load();
    releasePlacement();

    // Already sent and not placed yet: don't send it again on every block meanwhile.
    if (! news || (waiting && news->bpm == sentBpm))
        return;

    if (heardFifo.getFreeSpace() > 0)
    {
        {
            const auto w = heardFifo.write (1);
            heard[(size_t) w.startIndex1] = *news;
        }   // published here, before it's counted

        sentBpm = news->bpm;
        heardCount.fetch_add (1);
    }

    triggerAsyncUpdate();
}

void LabelVocalProcessor::play (const juce::AudioPlayHead::PositionInfo& position, double bpm, juce::AudioBuffer<float>& buffer) noexcept
{
    const auto* placed = claimPlacement();
    const auto rate = sampleRate.load();

    if (placed != nullptr && rate > 0)
    {
        const auto n = buffer.getNumSamples();
        const auto beatsPerSample = bpm / 60.0 / rate;
        auto beat = *position.getPpqPosition();

        // The host's loop, if a block can run past its end (hosts that don't split blocks there).
        auto loop = position.getLoopPoints().orFallback (juce::AudioPlayHead::LoopPoints());
        const auto looping = position.getIsLooping() && loop.ppqEnd - loop.ppqStart > 4 * beatsPerSample;

        for (int done = 0; done < n;)
        {
            auto length = n - done;
            auto wraps = false;

            if (looping && beat < loop.ppqEnd && beat + length * beatsPerSample > loop.ppqEnd + 0.5 * beatsPerSample)
            {
                length = juce::jlimit (1, length, (int) std::llround ((loop.ppqEnd - beat) / beatsPerSample));
                wraps = true;
            }

            renderer.render (placed->tempo.secondsAt (beat), rate, buffer, done, length);
            done += length;
            beat = wraps ? loop.ppqStart : beat + length * beatsPerSample;
        }
    }

    releasePlacement();
}

void LabelVocalProcessor::waitForPhrases (int heardUpTo) noexcept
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

    // First for the notes to be placed at the tempo this block heard, then for their phrases.
    while (placedCount.load() < heardUpTo && juce::Time::getMillisecondCounter() < giveUp)
        juce::Thread::sleep (2);

    const auto left = (int) (giveUp - juce::jmin (giveUp, juce::Time::getMillisecondCounter()));
    if (placedCount.load() < heardUpTo || ! renderer.waitUntilReady (left))
        gaveUp = true;
}

void LabelVocalProcessor::handleAsyncUpdate()
{
    // Learn the tempos the audio thread heard, then place the notes with them.
    auto learned = 0;
    auto changedTempo = false;
    {
        const auto r = heardFifo.read (heardFifo.getNumReady());
        learned = r.blockSize1 + r.blockSize2;

        const juce::ScopedLock sl (stateLock);
        r.forEach ([&] (int i)
        {
            const auto& h = heard[(size_t) i];
            if (! h.ifOneTempo || state.tempo.isConstant())
                changedTempo = state.tempo.setFrom (h.beat, h.bpm) || changedTempo;
        });
    }

    if (changedTempo || placement.load() == nullptr)
        updateScore();

    placedCount.fetch_add (learned);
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
    const auto [folder, language, score, tempo] = [this]
    {
        const juce::ScopedLock sl (stateLock);
        return std::tuple (state.voice, state.language, state.score, state.tempo);
    }();

    std::shared_ptr<const vocal::PhraseSinger> singer;
    auto notes = vocal::notesInSeconds (score, tempo);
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

    renderer.setScore (std::move (singer), std::move (notes), vocal::expressionInSeconds (score, tempo), vocal::RenderQuality::full);

    // The audio thread now reads the phrases at this tempo. Retire placements it isn't reading.
    placements.push_back (std::make_unique<const Placement> (Placement { tempo }));
    placement.store (placements.back().get());
    const auto* reading = placementInUse.load();
    placements.erase (std::remove_if (placements.begin(), placements.end() - 1,
                                      [reading] (const auto& p) { return p.get() != reading; }),
                      placements.end() - 1);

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
    object->setProperty ("tempo", tempoJson (state.tempo));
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
        s.tempo = tempoFromJson (parsed["tempo"]);   // absent (step 2): 120 bpm until the host plays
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
