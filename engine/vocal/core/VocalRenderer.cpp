#include "vocal/core/VocalRenderer.h"
#include "vocal/core/VocalScore.h"
#include <algorithm>

namespace label::vocal
{

namespace
{
    /** The stretch of timeline a phrase's sound can cover: its first sound starts before the
        first note (by its preutterance, well under a second), and it fades out just after the
        last note. Curves only matter inside it. */
    double phraseRenderStart (const Phrase& phrase)  { return phrase.front().start - 1.0; }
    double phraseRenderEnd (const Phrase& phrase)    { return phrase.back().end + 0.1; }

    /** For playing sung audio at the device's rate. Its table is made with the first TrackRenderer,
        off the audio thread. A device below the voice's 44.1 kHz isn't filtered for. */
    const SincResampler& voiceResampler()
    {
        static const SincResampler resampler (1.0);
        return resampler;
    }

    /** Adds `in` (mono, voice rate) into every channel of `buffer`, reading from `position`
        (samples into `in`) and stepping `step` samples per output sample. Returns the position
        after the last output sample. */
    double addResampled (const SincResampler& resampler, const float* in, int length, double position, double step,
                         juce::AudioBuffer<float>& buffer, int startSample, int numSamples) noexcept
    {
        const auto channels = buffer.getNumChannels();

        for (int i = 0; i < numSamples; ++i, position += step)
        {
            if (position < 0.0)
                continue;

            if (position >= length)
                return position + (numSamples - i) * step;

            const auto v = resampler.at (in, length, position);

            for (int ch = 0; ch < channels; ++ch)
                buffer.addSample (ch, startSample + i, v);
        }

        return position;
    }

    /** Min and max of the audio in each frame, for drawing its waveform. */
    std::vector<float> framePeaks (const juce::AudioBuffer<float>& audio, size_t frames)
    {
        std::vector<float> peaks (frames * 2, 0.0f);
        const auto samplesPerFrame = voiceSampleRate * framePeriodMs / 1000.0;

        for (size_t k = 0; k < frames; ++k)
        {
            const auto first = juce::jlimit (0, audio.getNumSamples(), (int) std::lround ((double) k * samplesPerFrame));
            const auto last = juce::jlimit (first, audio.getNumSamples(), (int) std::lround ((double) (k + 1) * samplesPerFrame));

            if (last > first)
            {
                const auto range = audio.findMinMax (0, first, last - first);
                peaks[k * 2] = range.getStart();
                peaks[k * 2 + 1] = range.getEnd();
            }
        }

        return peaks;
    }
}

VocalEngine::VocalEngine()
    : threads (std::make_unique<RenderThreads> (queue, juce::jmax (1, juce::SystemStats::getNumCpus() - 1), renderPriority)),
      auditionPool (juce::ThreadPoolOptions{}
                        .withThreadName ("Vocal audition")
                        .withNumberOfThreads (1))
{
}

VocalEngine::~VocalEngine()
{
    // First, so a render waiting on the voice helper (a DiffSinger phrase) stops waiting: the
    // plugin's host or Label would otherwise freeze here until the phrase was done.
    voiceHost.shutdown();

    // Then wait for every render to end, however long that takes, before anything is freed.
    // Renders use the analysis cache below. A time limit here freed the cache under renders
    // still analysing sounds when the PC was busy: they crashed in AnalysisCache::get
    // (7 Dec 2026; reproduced by tools/vocal-stress teardown). The wait is short: every
    // TrackRenderer has cancelled its renders before the engine closes (each holds the
    // engine), and a cancelled render stops between sounds (renderPhrase), auditions are a
    // single note, and DiffSinger renders stopped waiting on the helper above.
    threads.reset();
    auditionPool.removeAllJobs (true, -1);
}

void VocalEngine::renderWhenDue (std::vector<RenderQueue::Phrase> phrases)
{
    if (phrases.empty())
        return;

    queue.add (std::move (phrases));
    threads->wake();
}

std::shared_ptr<const Voicebank> VocalEngine::getVoicebank (const juce::File& folder, juce::String& error)
{
    const auto key = folder.getFullPathName();
    const auto otoTime = folder.getChildFile ("oto.ini").getLastModificationTime();

    {
        const std::scoped_lock sl (banksLock);

        if (auto it = banks.find (key); it != banks.end() && it->second.otoTime == otoTime)
            return it->second.bank;
    }

    auto bank = Voicebank::load (folder, error);

    if (bank != nullptr)
    {
        const std::scoped_lock sl (banksLock);
        banks[key] = { bank, otoTime };
    }

    return bank;
}

ColourList describeColours (const diffsinger::Voice* voice, const juce::String& speaker)
{
    ColourList colours;

    if (voice != nullptr)
        for (const auto& one : diffsinger::coloursOf (*voice))
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("speaker", juce::String::fromUTF8 (one.speaker.c_str()));
            o->setProperty ("name", juce::String::fromUTF8 (one.name.c_str()));
            colours.list.add (juce::var (o));
        }

    if (! colours.list.isEmpty())
        colours.sung = colours.list[(int) diffsinger::speakerNamed (voice->acoustic, speaker.toStdString())]["speaker"];

    return colours;
}

juce::Array<juce::var> describeLanguages (const diffsinger::Voice* voice)
{
    juce::Array<juce::var> codes;

    if (voice != nullptr)
        for (const auto& language : voice->languages)
            if (const auto code = juce::String::fromUTF8 (language.c_str()); languageCode (code) == code)
                codes.add (code);

    return codes;
}

juce::String VocalEngine::chooseColour (const juce::File& folder, const juce::String& language, const juce::String& asked, juce::String& speaker)
{
    juce::String error;
    const auto voice = folder != juce::File() && isDiffSinger (folder) ? getDiffSingerVoice (folder, language, error) : nullptr;

    if (voice == nullptr)
        return error.isNotEmpty() ? error : juce::String ("This voice has no colours to choose from.");

    const auto colours = diffsinger::coloursOf (*voice);
    const auto found = std::find_if (colours.begin(), colours.end(), [&] (const auto& one) { return juce::String::fromUTF8 (one.speaker.c_str()) == asked; });

    if (found == colours.end())
        return "This voice has no colour called \"" + asked + "\".";

    speaker = found == colours.begin() ? juce::String() : asked; // the first is what no colour means
    return {};
}

juce::var VocalEngine::describeSounds (const juce::File& folder, const juce::String& language)
{
    auto* o = new juce::DynamicObject();
    juce::var result (o);
    juce::Array<juce::var> sounds;

    if (folder == juce::File() || ! folder.isDirectory())
        o->setProperty ("kind", "none");
    else if (isDiffSinger (folder))
    {
        o->setProperty ("kind", "diffsinger");
        juce::String error;

        if (auto voice = getDiffSingerVoice (folder, language, error))
        {
            // The phonemes as a user types them: "aa" for "en/aa" in a multi-language voice, and
            // only those of the lyrics' language there.
            const auto& dictionary = voice->phonemizer().dictionary;
            const auto prefix = dictionary.language.empty() ? std::string() : dictionary.language + "/";
            std::vector<std::string> vowels, others;

            for (const auto& [symbol, kind] : dictionary.symbols)
            {
                if (! prefix.empty() && symbol.find ('/') != std::string::npos && symbol.rfind (prefix, 0) != 0)
                    continue;

                const auto bare = symbol.substr (symbol.find ('/') == std::string::npos ? 0 : symbol.find ('/') + 1);
                (kind == diffsinger::SymbolKind::vowel ? vowels : others).push_back (bare);
            }

            for (auto* list : { &vowels, &others })
            {
                std::sort (list->begin(), list->end());
                list->erase (std::unique (list->begin(), list->end()), list->end());

                for (const auto& s : *list)
                    sounds.add (juce::String::fromUTF8 (s.c_str()));
            }
        }
        else
        {
            o->setProperty ("error", error);
        }
    }
    else
    {
        juce::String error;

        if (auto bank = getVoicebank (folder, error))
        {
            o->setProperty ("kind", "utau");

            for (const auto& alias : bank->aliases())
                sounds.add (alias);
        }
        else
        {
            o->setProperty ("kind", "none");
            o->setProperty ("error", error);
        }
    }

    o->setProperty ("sounds", sounds);
    return result;
}

bool VocalEngine::isDiffSinger (const juce::File& folder)
{
    const auto key = folder.getFullPathName();
    const auto characterTime = folder.getChildFile ("character.yaml").getLastModificationTime();
    const auto configTime = folder.getChildFile ("dsconfig.yaml").getLastModificationTime();

    {
        const std::scoped_lock sl (banksLock);

        if (auto it = kinds.find (key); it != kinds.end() && it->second.characterTime == characterTime && it->second.configTime == configTime)
            return it->second.diffSinger;
    }

    const auto diffSinger = diffsinger::isDiffSingerVoice (folder);

    const std::scoped_lock sl (banksLock);
    kinds[key] = { characterTime, configTime, diffSinger };
    return diffSinger;
}

std::shared_ptr<const diffsinger::Voice> VocalEngine::getDiffSingerVoice (const juce::File& folder, const juce::String& language,
                                                                           juce::String& error)
{
    const auto key = folder.getFullPathName() + "|" + language;
    const auto configTime = folder.getChildFile ("dsconfig.yaml").getLastModificationTime();

    {
        const std::scoped_lock sl (banksLock);

        if (auto it = voices.find (key); it != voices.end() && it->second.configTime == configTime)
            return it->second.voice;
    }

    try
    {
        auto voice = std::make_shared<const diffsinger::Voice> (diffsinger::loadVoice (folder, language.toStdString()));

        const std::scoped_lock sl (banksLock);
        voices[key] = { voice, configTime };
        return voice;
    }
    catch (const diffsinger::VoiceError& e)
    {
        error = juce::String::fromUTF8 (e.what());
    }
    catch (const std::exception& e)
    {
        error = "Label couldn't load the DiffSinger voice in " + folder.getFullPathName() + ": " + juce::String::fromUTF8 (e.what());
    }

    return nullptr;
}

//==============================================================================
TrackRenderer::TrackRenderer()
    : resampler (voiceResampler())
{
    core->owner = this;
}

TrackRenderer::~TrackRenderer()
{
    cancelPendingUpdate();

    {
        const std::scoped_lock sl (core->lock);
        core->owner = nullptr;

        for (auto& [key, cancel] : core->pending)
            cancel->store (true);
    }

    // The audio thread may still be inside render(); wait for it to let go.
    current.store (nullptr);
    auditionNext.store (nullptr);
    for (int i = 0; i < 1000 && (inUse.load() != nullptr || auditionInUse.load() != nullptr); ++i)
        juce::Thread::sleep (1);
}

void VocalEngine::setVocodersFolder (const juce::File& folder)
{
    const std::scoped_lock sl (settingsLock);
    vocodersFolder = folder;
}

void VocalEngine::setSungStore (std::shared_ptr<SungStore> store)
{
    const std::scoped_lock sl (settingsLock);
    sungStore = std::move (store);
}

std::shared_ptr<SungStore> VocalEngine::getSungStore() const
{
    const std::scoped_lock sl (settingsLock);
    return sungStore;
}

juce::File VocalEngine::getVocodersFolder() const
{
    const std::scoped_lock sl (settingsLock);
    return vocodersFolder;
}

std::shared_ptr<const juce::AudioBuffer<float>> VocalEngine::findAudition (const std::string& key)
{
    const std::scoped_lock sl (auditionsLock);
    const auto it = std::find_if (auditions.begin(), auditions.end(), [&] (const auto& a) { return a.first == key; });

    if (it == auditions.end())
        return nullptr;

    auditions.splice (auditions.begin(), auditions, it); // most recent first
    return auditions.front().second;
}

void VocalEngine::keepAudition (const std::string& key, std::shared_ptr<const juce::AudioBuffer<float>> audio)
{
    const std::scoped_lock sl (auditionsLock);
    auditions.remove_if ([&] (const auto& a) { return a.first == key; });
    auditions.emplace_front (key, std::move (audio));

    while (auditions.size() > maxKeptAuditions)
        auditions.pop_back();
}

std::string TrackRenderer::keyFor (const juce::String& singerIdentity, const Phrase& phrase, const Expression& expression)
{
    // Everything that changes the sound, with times relative to the phrase's first note
    // (so a phrase moved in time is the same phrase). Rounded to 0.1 ms.
    juce::String key = singerIdentity;
    const auto origin = phrase.front().start;
    const auto ms = [] (double seconds) { return juce::String (juce::roundToInt (seconds * 10000.0)); };
    const auto milli = [] (float v) { return juce::String (juce::roundToInt (v * 1000.0f)); };

    for (const auto& n : phrase)
    {
        key << "|" << ms (n.start - origin) << "," << ms (n.end - origin) << "," << n.pitch << ","
            << juce::roundToInt (n.velocity * 1000.0f) << "," << n.lyric;

        const auto& e = n.expression;
        if (e != NoteExpression{})
            key << ",v" << milli (e.vibratoDepth) << "," << milli (e.vibratoRate) << "," << milli (e.vibratoDelay) << ",g" << milli (e.glide);

        for (const auto& s : n.sounds)
            key << ",p" << s.sound << ":" << juce::roundToInt (s.leadMs * 10.0f) << ":" << juce::roundToInt (s.overlapMs * 10.0f);
    }

    if (expression.strength != 1.0f)
        key << "|s" << milli (expression.strength);

    // Curves: the values the render will read, frame by frame over the phrase (a point
    // outside it changes nothing heard, so it must not force a new render).
    const auto from = phraseRenderStart (phrase), to = phraseRenderEnd (phrase);

    for (size_t c = 0; c < expression.curves.size(); ++c)
    {
        const auto& curve = expression.curves[c];

        if (curve.isEmpty())
            continue;

        juce::String values;
        bool any = false;

        for (auto t = from; t <= to; t += framePeriodMs / 1000.0)
        {
            const auto v = curve.valueAt (t);
            any = any || v != 0.0f;
            values << milli (v) << ",";
        }

        if (any)
            key << "|c" << (int) c << ":" << ms (from - origin) << ":" << juce::String::toHexString (values.hashCode64());
    }

    return key.toStdString();
}

void TrackRenderer::setScore (std::shared_ptr<const Voicebank> bank, std::vector<VocalNote> notes, const Expression& expression)
{
    setScore (singUtau (std::move (bank), engine->getAnalysis()), std::move (notes), expression);
}

void TrackRenderer::setScore (std::shared_ptr<const PhraseSinger> singer, std::vector<VocalNote> notes, const Expression& expression,
                              RenderQuality quality)
{
    std::vector<Part> parts;
    parts.push_back ({ std::move (singer), std::move (notes), quality });
    setScore (std::move (parts), expression);
}

void TrackRenderer::setScore (std::vector<Part> parts, const Expression& expression)
{
    JUCE_ASSERT_MESSAGE_THREAD
    wanted.clear();

    for (auto& part : parts)
    {
        if (part.singer == nullptr)
            continue;

        // The key starts with the voice, so the same phrase in two voices is two renders.
        const auto identity = part.singer->identity();

        for (auto& phrase : splitPhrases (std::move (part.notes)))
        {
            auto around = expression.slice (phraseRenderStart (phrase), phraseRenderEnd (phrase));
            auto key = keyFor (identity, phrase, around);
            const auto start = phrase.front().start;
            wanted.push_back ({ std::move (key), start, std::move (phrase), std::move (around), part.singer, part.quality });
        }
    }

    std::set<std::string> keys;
    for (const auto& w : wanted)
        keys.insert (w.key);

    std::vector<RenderQueue::Phrase> jobs;

    {
        const std::scoped_lock sl (core->lock);

        // Stop renders nobody wants any more; drop finished phrases no longer in the song
        // (an undo that brings one back re-renders it).
        for (auto it = core->pending.begin(); it != core->pending.end();)
        {
            if (keys.count (it->first) == 0)
            {
                it->second->store (true);
                it = core->pending.erase (it);
            }
            else
            {
                ++it;
            }
        }

        // A phrase that couldn't be sung (a helper that crashed, a voice that failed) is tried
        // again after a while, not on every edit.
        const auto now = juce::Time::getMillisecondCounterHiRes();

        for (auto it = core->done.begin(); it != core->done.end();)
        {
            const auto failedLongAgo = it->second->error.isNotEmpty() && now - it->second->failedAt > 10000.0;

            // A recording the voicebank lacked that is there now: sing the phrase again with it.
            const auto& lacked = it->second->unplayable;
            const auto putBack = std::any_of (lacked.begin(), lacked.end(), [] (const auto& s) { return s.absent && juce::File (s.file).existsAsFile(); });

            it = keys.count (it->first) == 0 || failedLongAgo || putBack ? core->done.erase (it) : std::next (it);
        }

        for (const auto& w : wanted)
        {
            // Done at this quality or better, or being rendered: nothing to do. A phrase done in
            // draft keeps playing until its full render replaces it.
            if (core->pending.count (w.key) > 0)
                continue;

            if (auto it = core->done.find (w.key); it != core->done.end() && it->second->quality >= w.quality)
                continue;

            auto cancel = std::make_shared<std::atomic<bool>> (false);
            core->pending.emplace (w.key, cancel);

            // The engine waits for its jobs before it goes away, so its analysis cache outlives them.
            RenderQueue::Phrase job;
            job.start = phraseRenderStart (w.phrase);
            job.end = phraseRenderEnd (w.phrase);
            job.slow = ! w.singer->singsQuickly();
            job.cancelled = cancel;
            job.render = [shared = core, key = w.key, phrase = w.phrase, expression = w.expression, singer = w.singer, cancel,
                                       quality = w.quality, store = engine->getSungStore()]
            {
                if (cancel->load())
                    return;

                auto result = std::make_shared<PhraseAudio>();
                result->quality = quality;
                const auto origin = phrase.front().start;
                RenderedPhrase rendered;

                // One sung before (in an earlier run, or before an edit that was undone) isn't sung again.
                const auto madeFrom = store != nullptr ? singer->madeFrom() : juce::String();
                const auto keptAs = key + "\n" + madeFrom.toStdString();

                if (auto kept = madeFrom.isNotEmpty() ? store->find (keptAs, quality) : std::nullopt)
                {
                    rendered = std::move (kept->phrase);
                    rendered.start += origin;
                    for (auto& p : rendered.phonemes)
                        p.begin += origin;
                    result->missing = std::move (kept->missing);
                    result->quality = kept->quality;
                }
                else
                {
                    rendered = singer->sing (phrase, expression, quality, result->missing, result->error, cancel.get());

                    if (madeFrom.isNotEmpty() && result->error.isEmpty() && ! cancel->load())
                    {
                        SungStore::Sung sung { rendered, result->missing, quality };
                        sung.phrase.start -= origin;
                        for (auto& p : sung.phrase.phonemes)
                            p.begin -= origin;
                        store->keep (keptAs, sung);
                    }
                }

                if (cancel->load())
                    return;

                if (result->error.isNotEmpty())
                    result->failedAt = juce::Time::getMillisecondCounterHiRes();

                result->offset = rendered.start - origin;
                result->audio = std::move (rendered.audio);
                result->basePitch = std::move (rendered.basePitch);
                result->pitch = std::move (rendered.pitch);
                result->peaks = result->audio.getNumChannels() > 0 ? framePeaks (result->audio, result->pitch.size()) : std::vector<float> {};
                result->phonemes = std::move (rendered.phonemes);
                result->unplayable = std::move (rendered.unplayable);

                for (auto& p : result->phonemes)
                    p.begin -= origin;

                const std::scoped_lock sl (shared->lock);

                if (auto it = shared->pending.find (key); it != shared->pending.end() && it->second == cancel)
                {
                    shared->pending.erase (it);

                    // Never replace a better render with a worse one (a full render that failed
                    // keeps the draft playing; a stale draft doesn't replace a full render).
                    const auto existing = shared->done.find (key);
                    const auto keepExisting = existing != shared->done.end() && existing->second->error.isEmpty()
                                           && (result->error.isNotEmpty() || existing->second->quality > result->quality);

                    if (! keepExisting)
                        shared->done[key] = std::move (result);

                    if (shared->owner != nullptr)
                        shared->owner->triggerAsyncUpdate();
                }
            };
            jobs.push_back (std::move (job));
        }
    }

    engine->renderWhenDue (std::move (jobs));
    publish();
}

void TrackRenderer::handleAsyncUpdate()
{
    publish();
    takeAudition();
}

void TrackRenderer::publish()
{
    auto playlist = std::make_unique<Playlist>();
    std::vector<NotePhoneme> nextPhonemes;
    Status next;
    next.phrases = (int) wanted.size();

    {
        const std::scoped_lock sl (core->lock);

        for (const auto& w : wanted)
        {
            const auto it = core->done.find (w.key);

            if (it == core->done.end() || it->second->error.isNotEmpty())
            {
                auto end = w.start;
                for (const auto& n : w.phrase)
                    end = std::max (end, n.end);
                next.silent.push_back ({ w.start, end, it != core->done.end() });
            }

            if (it != core->done.end())
            {
                const auto& audio = it->second;

                // A draft counts as rendered only while drafts are what is wanted (an export
                // waits for full renders), but it plays until its full render replaces it.
                if (audio->quality >= w.quality)
                    ++next.rendered;

                if (audio->error.isNotEmpty() && next.problem.isEmpty())
                    next.problem = audio->error;

                // A phrase that couldn't be sung has no audio: nothing for the audio thread to play.
                if (audio->audio.getNumChannels() > 0 && audio->audio.getNumSamples() > 0)
                {
                    playlist->segments.push_back ({ w.start + audio->offset, audio.get() });
                    playlist->keepAlive.push_back (audio);
                }

                for (const auto& lyric : audio->missing)
                    next.missing.addIfNotAlreadyThere (lyric);

                for (const auto& sound : audio->unplayable)
                    if (std::find (next.unplayable.begin(), next.unplayable.end(), sound) == next.unplayable.end())
                        next.unplayable.push_back (sound);

                for (const auto& p : audio->phonemes)
                    if (p.note < w.phrase.size())
                        nextPhonemes.push_back ({ w.phrase[p.note].source, p.alias, w.start + p.begin, p.overlap,
                                                  p.word >= 0 && (size_t) p.word < w.phrase.size() ? w.phrase[(size_t) p.word].source : -1 });
            }
        }
    }

    std::stable_sort (next.silent.begin(), next.silent.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    std::sort (playlist->segments.begin(), playlist->segments.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    // The editor redraws only when what is heard changed.
    const auto* previous = current.load();
    const auto sameAudio = previous != nullptr && previous->segments.size() == playlist->segments.size()
                        && std::equal (previous->segments.begin(), previous->segments.end(), playlist->segments.begin(),
                                       [] (const auto& a, const auto& b) { return a.audio == b.audio && std::abs (a.start - b.start) < 1e-9; });

    if (! sameAudio)
        ++generation;

    next.generation = generation;
    phonemes = std::move (nextPhonemes);

    current.store (playlist.get());
    playlists.push_back (std::move (playlist));
    retireOldPlaylists();

    bool changed = false;

    {
        const std::scoped_lock sl (statusLock);
        changed = next.phrases != status.phrases || next.rendered != status.rendered || next.missing != status.missing
               || next.unplayable != status.unplayable
               || next.problem != status.problem || next.silent != status.silent
               || next.generation != status.generation;
        status = std::move (next);
    }

    readyCondition.notify_all();

    if (changed && onStatusChanged)
        onStatusChanged();
}

void TrackRenderer::retireOldPlaylists()
{
    const auto* live = current.load();
    const auto* reading = inUse.load();

    playlists.erase (std::remove_if (playlists.begin(), playlists.end(),
                                     [&] (const auto& p) { return p.get() != live && p.get() != reading; }),
                     playlists.end());
}

juce::Array<juce::var> TrackRenderer::toVar (const std::vector<UnplayableSound>& sounds)
{
    juce::Array<juce::var> list;

    for (const auto& s : sounds)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("lyric", s.lyric);
        o->setProperty ("file", s.file);
        list.add (juce::var (o));
    }

    return list;
}

juce::Array<juce::var> TrackRenderer::toVar (const std::vector<Silence>& silent)
{
    juce::Array<juce::var> flat;
    for (const auto& s : silent)
        flat.addArray (juce::Array<juce::var> { s.start, s.end, s.failed ? 1 : 0 });
    return flat;
}

TrackRenderer::Status TrackRenderer::getStatus() const
{
    const std::scoped_lock sl (statusLock);
    return status;
}

bool TrackRenderer::waitUntilReady (int timeoutMs) const
{
    std::unique_lock ul (statusLock);
    return readyCondition.wait_for (ul, std::chrono::milliseconds (timeoutMs), [this] { return status.isReady(); });
}

bool TrackRenderer::waitWhileRendering (int stallMs) const
{
    std::unique_lock ul (statusLock);

    while (! status.isReady())
    {
        const auto phrases = status.phrases, rendered = status.rendered, generation = status.generation;
        const auto moved = [&] { return status.isReady() || status.phrases != phrases || status.rendered != rendered
                                     || status.generation != generation; };

        if (! readyCondition.wait_for (ul, std::chrono::milliseconds (stallMs), moved))
            return false;
    }

    return true;
}

juce::MemoryBlock TrackRenderer::getView() const
{
    JUCE_ASSERT_MESSAGE_THREAD
    std::vector<float> data { 1.0f, 0.0f };

    if (const auto* playlist = current.load())
    {
        data[1] = (float) playlist->segments.size();

        for (const auto& segment : playlist->segments)
        {
            const auto& a = *segment.audio;
            const auto frames = std::min (a.pitch.size(), a.basePitch.size());
            data.push_back ((float) segment.start);
            data.push_back ((float) frames);

            for (size_t k = 0; k < frames; ++k)
            {
                data.push_back (a.basePitch[k]);
                data.push_back (a.pitch[k]);
                data.push_back (k * 2 + 1 < a.peaks.size() ? a.peaks[k * 2] : 0.0f);
                data.push_back (k * 2 + 1 < a.peaks.size() ? a.peaks[k * 2 + 1] : 0.0f);
            }
        }
    }

    return { data.data(), data.size() * sizeof (float) };
}

//==============================================================================
namespace
{
    /** A soft tone at a note's pitch (voiceSampleRate), standing in for an audition that isn't
        sung yet: a few quiet harmonics, faded in and out so it never clicks. */
    juce::AudioBuffer<float> auditionTone (int pitch, double seconds)
    {
        const auto hz = 440.0 * std::pow (2.0, (pitch - 69) / 12.0);
        const auto count = (int) ((juce::jlimit (0.1, 2.0, seconds) + 0.05) * voiceSampleRate);
        const auto attack = (int) (0.015 * voiceSampleRate), release = (int) (0.08 * voiceSampleRate);
        juce::AudioBuffer<float> tone (1, count);
        auto* out = tone.getWritePointer (0);

        for (int i = 0; i < count; ++i)
        {
            const auto phase = juce::MathConstants<double>::twoPi * hz * i / voiceSampleRate;
            const auto envelope = std::min ({ 1.0, (double) i / attack, (double) (count - 1 - i) / release });
            out[i] = (float) (0.12 * envelope * (std::sin (phase) + 0.3 * std::sin (2 * phase) + 0.1 * std::sin (3 * phase)));
        }

        return tone;
    }
}

void TrackRenderer::audition (std::shared_ptr<const Voicebank> bank, int pitch, const juce::String& lyric, double seconds)
{
    if (bank != nullptr)
        audition (singUtau (std::move (bank), engine->getAnalysis()), auditionPhrase (pitch, lyric, seconds));
}

void TrackRenderer::audition (std::shared_ptr<const PhraseSinger> singer, Phrase notes)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (singer == nullptr || notes.empty())
        return;

    int id = 0;
    {
        const std::scoped_lock sl (core->lock);
        id = ++core->auditionRequested;
        core->auditionToneId = 0;
    }

    const auto quick = singer->singsQuickly();
    const auto key = keyFor (singer->identity(), notes, {});

    // A slow voice: what it sang before plays at once; otherwise a tone stands in if it is late.
    if (! quick)
    {
        if (const auto kept = engine->findAudition (key))
        {
            {
                const std::scoped_lock sl (core->lock);
                core->auditionReady = std::make_unique<juce::AudioBuffer<float>> (*kept);
                core->auditionReadyId = id;
            }

            takeAudition();
            return;
        }

        const auto pitch = notes.front().pitch;
        const auto seconds = notes.back().end - notes.front().start;

        // JUCE's timer thread can fire a new timer early (it counts time that passed before the
        // timer was added), so the tone checks the clock and waits out what's left.
        const auto due = juce::Time::getMillisecondCounterHiRes() + toneAfterMs;
        auto tone = std::make_shared<std::function<void()>>();
        *tone = [shared = core, id, pitch, seconds, due, weak = std::weak_ptr<std::function<void()>> (tone)]
        {
            if (const auto left = due - juce::Time::getMillisecondCounterHiRes(); left > 1)
            {
                if (auto again = weak.lock())
                    juce::Timer::callAfterDelay ((int) std::ceil (left), [again] { (*again)(); });
                return;
            }

            const std::scoped_lock sl (shared->lock);

            if (shared->owner != nullptr && id == shared->auditionRequested && shared->auditionReadyId != id)
            {
                shared->auditionToneId = id;
                shared->auditionTonePitch = pitch;
                shared->auditionToneSeconds = seconds;
                shared->owner->triggerAsyncUpdate();
            }
        };
        juce::Timer::callAfterDelay (toneAfterMs, [tone] { (*tone)(); });
    }

    engine->getAuditionPool().addJob ([shared = core, singer = std::move (singer), notes = std::move (notes), id, quick, key,
                                       eng = &engine.get()]
    {
        {
            const std::scoped_lock sl (shared->lock);
            if (id != shared->auditionRequested)
                return; // a newer audition was asked for while this one waited
        }

        juce::StringArray missing;
        juce::String error;
        auto rendered = singer->sing (notes, {}, quick ? RenderQuality::full : RenderQuality::audition, missing, error, nullptr);

        if (rendered.audio.getNumSamples() == 0)
            return;

        // Kept even if a newer audition replaced it meanwhile: dragging back plays it at once.
        if (! quick)
            eng->keepAudition (key, std::make_shared<const juce::AudioBuffer<float>> (rendered.audio));

        const std::scoped_lock sl (shared->lock);

        if (id == shared->auditionRequested)
        {
            shared->auditionReady = std::make_unique<juce::AudioBuffer<float>> (std::move (rendered.audio));
            shared->auditionReadyId = id;

            if (shared->owner != nullptr)
                shared->owner->triggerAsyncUpdate();
        }
    });
}

void TrackRenderer::takeAudition()
{
    std::unique_ptr<juce::AudioBuffer<float>> audio;
    int id = 0, toneId = 0, tonePitch = 60;
    double toneSeconds = 0;

    {
        const std::scoped_lock sl (core->lock);
        audio = std::move (core->auditionReady);
        id = core->auditionReadyId;
        toneId = std::exchange (core->auditionToneId, 0);
        tonePitch = core->auditionTonePitch;
        toneSeconds = core->auditionToneSeconds;
    }

    // The voice, unless a tone already stood in for this audition (it would play over it); else
    // the tone, if the voice is late.
    juce::AudioBuffer<float> handOver;
    int handOverId = 0;

    if (audio != nullptr && id != auditionLiveId)
        handOver = std::move (*audio), handOverId = id;
    else if (audio == nullptr && toneId != 0 && toneId != auditionLiveId)
        handOver = auditionTone (tonePitch, toneSeconds), handOverId = toneId;

    if (handOverId != 0)
    {
        auto clip = std::make_unique<AuditionClip>();
        clip->id = handOverId;
        clip->audio = std::move (handOver);
        auditionLiveId = handOverId;
        auditionNext.store (clip.get());
        auditionClips.push_back (std::move (clip));
    }

    const auto* live = auditionNext.load();
    const auto* reading = auditionInUse.load();
    auditionClips.erase (std::remove_if (auditionClips.begin(), auditionClips.end(),
                                         [&] (const auto& c) { return c.get() != live && c.get() != reading; }),
                         auditionClips.end());
}

void TrackRenderer::stopAudition()
{
    JUCE_ASSERT_MESSAGE_THREAD

    {
        const std::scoped_lock sl (core->lock);
        ++core->auditionRequested; // a render still in flight is no longer wanted
        core->auditionReady.reset();
        core->auditionToneId = 0;
    }

    auditionNext.store (nullptr);
    takeAudition();
}

void TrackRenderer::renderAudition (double sampleRate, juce::AudioBuffer<float>& buffer, int startSample, int numSamples) noexcept
{
    const AuditionClip* clip = nullptr;
    do
    {
        clip = auditionNext.load();
        auditionInUse.store (clip);
    }
    while (clip != auditionNext.load());

    if (clip != nullptr && sampleRate > 0)
    {
        if (clip->id != auditionPlayingId)
        {
            auditionPlayingId = clip->id;
            auditionPosition = 1.0;
        }

        const auto length = clip->audio.getNumSamples();

        if (auditionPosition < length - 2)
            auditionPosition = addResampled (resampler, clip->audio.getReadPointer (0), length, auditionPosition, voiceSampleRate / sampleRate,
                                             buffer, startSample, numSamples);
    }

    auditionInUse.store (nullptr);
}

void TrackRenderer::render (double startSeconds, double sampleRate, juce::AudioBuffer<float>& buffer, int startSample, int numSamples) noexcept
{
    // Claim the current list: re-check after marking it in use, so a swap in between
    // can't delete it under us.
    const Playlist* playlist = nullptr;
    do
    {
        playlist = current.load();
        inUse.store (playlist);
    }
    while (playlist != current.load());

    if (playlist != nullptr && sampleRate > 0)
    {
        const auto endSeconds = startSeconds + numSamples / sampleRate;

        for (const auto& segment : playlist->segments)
        {
            if (segment.start >= endSeconds)
                break;

            const auto& audio = segment.audio->audio;
            const auto length = audio.getNumSamples();

            if (length < 4 || segment.start + length / voiceSampleRate <= startSeconds)
                continue;

            // Each output sample reads the phrase at its own time.
            addResampled (resampler, audio.getReadPointer (0), length, (startSeconds - segment.start) * voiceSampleRate,
                          voiceSampleRate / sampleRate, buffer, startSample, numSamples);
        }
    }

    inUse.store (nullptr);
}

} // namespace label::vocal
