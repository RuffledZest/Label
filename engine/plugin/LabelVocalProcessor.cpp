#include "plugin/LabelVocalProcessor.h"
#include "plugin/LabelVocalEditor.h"
#include "vocal/english/Arpasing.h"
#include "vocal/english/English.h"

namespace label::plugin
{

namespace
{
    const char* formatName = "Label Vocal";

    /** Bouncing: the longest a block waits for its notes to be placed, and for its phrases while
        none of them finishes. A busy PC (8 Dec 2026: every CPU thread taken by other programs, the
        render threads at low priority) made a fixed minute too short for a whole song, and the
        bounce came out silent; rendering that still gets somewhere is now waited for however long it
        takes. A DiffSinger phrase at full quality takes seconds, and a helper that hangs is given up
        on by the voice host itself, so two minutes without a phrase means a render is stuck. */
    constexpr int offlineWaitMs = 120000;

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

    /** A settings file in Label's settings folder: "Preferences" is Label's own (read only here:
        Label keeps it open and would write over a change), "Label Vocal" the plugin's. */
    std::unique_ptr<juce::PropertiesFile> openSettings (const juce::String& name)
    {
        juce::PropertiesFile::Options options;
        options.applicationName = name;
        options.folderName = LABEL_PRODUCT_NAME;
        options.filenameSuffix = ".xml";
        options.storageFormat = juce::PropertiesFile::storeAsXML;

       #if JUCE_LINUX || JUCE_BSD
        // Where Label keeps its settings on Linux (DawEngine's openSettings): ~/.config/Label.
        const auto folder = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".config/" LABEL_PRODUCT_NAME);
        return std::make_unique<juce::PropertiesFile> (folder.getChildFile (name + ".xml"), options);
       #else
        return std::make_unique<juce::PropertiesFile> (options);
       #endif
    }

    juce::File folderSetting (juce::PropertiesFile& settings, const char* key)
    {
        const auto path = settings.getValue (key);
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    }

    /** The vocoders folder: Label Vocal's own choice, else Label's. */
    juce::File savedVocodersFolder()
    {
        if (const auto own = folderSetting (*openSettings ("Label Vocal"), "vocodersFolder"); own != juce::File())
            return own;

        return folderSetting (*openSettings ("Preferences"), "vocodersFolder");
    }
}

LabelVocalProcessor::LabelVocalProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    // The vocal engine is shared by every Label Vocal in the host: the first one sets it up.
    if (engine->getVocodersFolder() == juce::File())
        engine->setVocodersFolder (savedVocodersFolder());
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

    const auto* host = getPlayHead();
    const auto position = host != nullptr ? host->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();
    const auto bpm = position ? position->getBpm().orFallback (120.0) : 0.0;
    const auto playing = position && bpm > 0 && position->getIsPlaying() && position->getPpqPosition();

    if (position && bpm > 0)
    {
        listenToTempo (*position, bpm, buffer.getNumSamples());
        publishPosition (*position, playing);
    }
    else
    {
        hostPlaying = false;
    }

    if (! playing)
    {
        // Stopped: the note the editor is auditioning, if any.
        renderer.renderAudition (sampleRate.load(), buffer, 0, buffer.getNumSamples());
        return;
    }

    if (isNonRealtime())
        waitForPhrases (heardCount.load());

    play (*position, bpm, buffer);
}

void LabelVocalProcessor::publishPosition (const juce::AudioPlayHead::PositionInfo& position, bool playing) noexcept
{
    if (const auto sig = position.getTimeSignature())
    {
        hostNumerator = sig->numerator;
        hostDenominator = sig->denominator;
    }

    if (const auto ppq = position.getPpqPosition())
    {
        if (const auto* placed = claimPlacement())
            hostSeconds = placed->tempo.secondsAt (*ppq);

        releasePlacement();
    }

    hostPlaying = playing;
}

LabelVocalProcessor::HostPosition LabelVocalProcessor::getHostPosition() const noexcept
{
    return { hostSeconds.load(), hostPlaying.load(), hostNumerator.load(), hostDenominator.load() };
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

    // Gave up once already on this score (a stuck render): play what is ready rather than wait
    // that long again on every block (it would make a bounce take hours).
    if (gaveUp.load())
        return;

    const auto giveUp = juce::Time::getMillisecondCounter() + (juce::uint32) offlineWaitMs;

    // First for the notes to be placed at the tempo this block heard, then for their phrases.
    while (placedCount.load() < heardUpTo && juce::Time::getMillisecondCounter() < giveUp)
        juce::Thread::sleep (2);

    if (placedCount.load() < heardUpTo || ! renderer.waitWhileRendering (offlineWaitMs))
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
            // English lyrics: an English bank's own sounds, or a Japanese bank's nearest.
            if (language == "en")
                notes = vocal::english::forBank (std::move (notes), *bank);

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
LabelVocalProcessor::Part LabelVocalProcessor::getPart() const
{
    const juce::ScopedLock sl (stateLock);
    return { state.voice, state.language, state.score };
}

void LabelVocalProcessor::applyPart (Part part)
{
    JUCE_ASSERT_MESSAGE_THREAD
    {
        const juce::ScopedLock sl (stateLock);
        state.voice = std::move (part.voice);
        state.language = std::move (part.language);
        state.score = std::move (part.score);
    }

    changed();
}

void LabelVocalProcessor::edit (const juce::String& name, Part part, Gesture gesture)
{
    JUCE_ASSERT_MESSAGE_THREAD
    part.language = languageOf (part.language);
    part.score = vocal::tidied (std::move (part.score));
    const auto before = getPart();
    const auto changes = part != before;

    // An update or end without its start (the start was lost): an edit of its own.
    if ((gesture == Gesture::update || gesture == Gesture::end) && ! inGesture)
        gesture = Gesture::none;

    switch (gesture)
    {
        case Gesture::none:
            if (! changes)
                return;
            history.record (name, before);
            break;

        case Gesture::start:
            inGesture = true;
            history.record (name, before);
            break;

        case Gesture::update:
            break;

        case Gesture::end:
            inGesture = false;
            // A drag that ended where it started leaves no step behind.
            if (const auto* started = history.lastBefore(); started != nullptr && *started == part)
                history.dropLast();
            break;
    }

    if (changes)
        applyPart (std::move (part));
    else if (onChange != nullptr)
        onChange();     // the undo list changed
}

bool LabelVocalProcessor::undo()
{
    JUCE_ASSERT_MESSAGE_THREAD
    inGesture = false;
    auto part = history.undo (getPart());
    if (! part)
        return false;

    applyPart (std::move (*part));
    return true;
}

bool LabelVocalProcessor::redo()
{
    JUCE_ASSERT_MESSAGE_THREAD
    inGesture = false;
    auto part = history.redo (getPart());
    if (! part)
        return false;

    applyPart (std::move (*part));
    return true;
}

juce::String LabelVocalProcessor::audition (int pitch, const juce::String& lyric, double seconds)
{
    JUCE_ASSERT_MESSAGE_THREAD
    const auto folder = getVoiceFolder();
    juce::String error;
    auto bank = folder != juce::File() && ! engine->isDiffSinger (folder) ? engine->getVoicebank (folder, error) : nullptr;

    if (bank == nullptr)
        return folder == juce::File() ? "Choose a voice first." : "Only UTAU voices sing notes as you place them.";

    renderer.audition (std::move (bank), juce::jlimit (0, 127, pitch), lyric.isNotEmpty() ? lyric : juce::String (vocal::defaultLyric), seconds);
    return {};
}

vocal::TempoMap LabelVocalProcessor::getPlacedTempo() const
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (const auto* placed = placement.load())
        return placed->tempo;

    const juce::ScopedLock sl (stateLock);
    return state.tempo;
}

juce::File LabelVocalProcessor::getVocodersFolder() const
{
    return engine->getVocodersFolder();
}

void LabelVocalProcessor::setVocodersFolder (const juce::File& folder)
{
    JUCE_ASSERT_MESSAGE_THREAD
    auto settings = openSettings ("Label Vocal");
    settings->setValue ("vocodersFolder", folder.getFullPathName());
    settings->saveIfNeeded();

    engine->setVocodersFolder (folder);
    updateScore();   // a DiffSinger voice may sing now

    if (onChange != nullptr)
        onChange();
}

juce::Point<int> LabelVocalProcessor::getWindowSize() const
{
    const juce::ScopedLock sl (stateLock);
    return state.window;
}

void LabelVocalProcessor::setWindowSize (juce::Point<int> size)
{
    // The window's size isn't the song: the host's project isn't marked unsaved for it.
    const juce::ScopedLock sl (stateLock);
    state.window = size;
}

juce::File LabelVocalProcessor::getVoiceFolder() const
{
    const juce::ScopedLock sl (stateLock);
    return state.voice;
}

void LabelVocalProcessor::setVoiceFolder (const juce::File& folder)
{
    auto part = getPart();
    part.voice = folder;
    edit ("Choose Voice", std::move (part));
}

juce::String LabelVocalProcessor::getLanguage() const
{
    const juce::ScopedLock sl (stateLock);
    return state.language;
}

void LabelVocalProcessor::setLanguage (const juce::String& language)
{
    auto part = getPart();
    part.language = languageOf (language);
    edit ("Change Language", std::move (part));
}

vocal::Score LabelVocalProcessor::getScore() const
{
    const juce::ScopedLock sl (stateLock);
    return state.score;
}

void LabelVocalProcessor::setScore (vocal::Score score)
{
    auto part = getPart();
    part.score = std::move (score);
    edit ("Edit Notes", std::move (part));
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
    auto part = getPart();
    part.score.notes = std::move (imported.notes);
    edit ("Import MIDI", std::move (part));
    return {};
}

void LabelVocalProcessor::setLyrics (const juce::String& text)
{
    auto part = getPart();
    vocal::applyLyrics (part.score, text, part.language);
    edit ("Enter Lyrics", std::move (part));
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
    if (state.window.x > 0 && state.window.y > 0)
        object->setProperty ("window", juce::Array<juce::var> { state.window.x, state.window.y });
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
        if (const auto* window = parsed["window"].getArray(); window != nullptr && window->size() == 2)
            s.window = { juce::jlimit (0, 8192, (int) window->getReference (0)), juce::jlimit (0, 8192, (int) window->getReference (1)) };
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
    history.clear();    // the host replaced the part (opened a project, its own undo): old steps don't apply
    inGesture = false;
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
