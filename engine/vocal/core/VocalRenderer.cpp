#include "vocal/core/VocalRenderer.h"

namespace label::vocal
{

VocalEngine::VocalEngine()
    : pool (juce::ThreadPoolOptions{}
                .withThreadName ("Vocal render")
                .withNumberOfThreads (juce::jmax (1, juce::SystemStats::getNumCpus() - 1))
                .withDesiredThreadPriority (juce::Thread::Priority::low))
{
}

VocalEngine::~VocalEngine()
{
    pool.removeAllJobs (true, 10000);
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

//==============================================================================
TrackRenderer::TrackRenderer()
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
    for (int i = 0; i < 1000 && inUse.load() != nullptr; ++i)
        juce::Thread::sleep (1);
}

std::string TrackRenderer::keyFor (const Voicebank& bank, const Phrase& phrase)
{
    // Everything that changes the sound, with times relative to the phrase's first note
    // (so a phrase moved in time is the same phrase). Rounded to 0.1 ms.
    juce::String key = bank.getFolder().getFullPathName();
    const auto origin = phrase.front().start;
    const auto ms = [] (double seconds) { return juce::String (juce::roundToInt (seconds * 10000.0)); };

    for (const auto& n : phrase)
        key << "|" << ms (n.start - origin) << "," << ms (n.end - origin) << "," << n.pitch << ","
            << juce::roundToInt (n.velocity * 1000.0f) << "," << n.lyric;

    return key.toStdString();
}

void TrackRenderer::setScore (std::shared_ptr<const Voicebank> bank, std::vector<VocalNote> notes)
{
    JUCE_ASSERT_MESSAGE_THREAD
    voicebank = std::move (bank);
    wanted.clear();

    if (voicebank != nullptr)
        for (auto& phrase : splitPhrases (std::move (notes)))
            wanted.push_back ({ keyFor (*voicebank, phrase), phrase.front().start, std::move (phrase) });

    std::set<std::string> keys;
    for (const auto& w : wanted)
        keys.insert (w.key);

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

        for (auto it = core->done.begin(); it != core->done.end();)
            it = keys.count (it->first) == 0 ? core->done.erase (it) : std::next (it);

        for (const auto& w : wanted)
        {
            if (core->done.count (w.key) > 0 || core->pending.count (w.key) > 0)
                continue;

            auto cancel = std::make_shared<std::atomic<bool>> (false);
            core->pending.emplace (w.key, cancel);

            // The engine waits for its jobs before it goes away, so its analysis cache outlives them.
            engine->getPool().addJob ([shared = core, key = w.key, phrase = w.phrase, bank = voicebank, cancel,
                                       analysis = &engine->getAnalysis()]
            {
                if (cancel->load())
                    return;

                auto result = std::make_shared<PhraseAudio>();
                auto rendered = renderPhrase (*bank, phrase, *analysis, result->missing, cancel.get());

                if (cancel->load())
                    return;

                result->offset = rendered.start - phrase.front().start;
                result->audio = std::move (rendered.audio);

                const std::scoped_lock sl (shared->lock);

                if (auto it = shared->pending.find (key); it != shared->pending.end() && it->second == cancel)
                {
                    shared->pending.erase (it);
                    shared->done[key] = std::move (result);

                    if (shared->owner != nullptr)
                        shared->owner->triggerAsyncUpdate();
                }
            });
        }
    }

    publish();
}

void TrackRenderer::handleAsyncUpdate()
{
    publish();
}

void TrackRenderer::publish()
{
    auto playlist = std::make_unique<Playlist>();
    Status next;
    next.phrases = (int) wanted.size();

    {
        const std::scoped_lock sl (core->lock);

        for (const auto& w : wanted)
        {
            if (auto it = core->done.find (w.key); it != core->done.end())
            {
                const auto& audio = it->second;
                playlist->segments.push_back ({ w.start + audio->offset, audio.get() });
                playlist->keepAlive.push_back (audio);
                ++next.rendered;

                for (const auto& lyric : audio->missing)
                    next.missing.addIfNotAlreadyThere (lyric);
            }
        }
    }

    std::sort (playlist->segments.begin(), playlist->segments.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    current.store (playlist.get());
    playlists.push_back (std::move (playlist));
    retireOldPlaylists();

    bool changed = false;

    {
        const std::scoped_lock sl (statusLock);
        changed = next.phrases != status.phrases || next.rendered != status.rendered || next.missing != status.missing;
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
        const auto step = voiceSampleRate / sampleRate;
        const auto channels = buffer.getNumChannels();

        for (const auto& segment : playlist->segments)
        {
            if (segment.start >= endSeconds)
                break;

            const auto& audio = segment.audio->audio;
            const auto length = audio.getNumSamples();

            if (length < 4 || segment.start + length / voiceSampleRate <= startSeconds)
                continue;

            // Each output sample reads the phrase at its own time: 4-point (cubic Hermite)
            // interpolation from the voice's 44.1 kHz to the device rate.
            const auto* in = audio.getReadPointer (0);
            auto position = (startSeconds - segment.start) * voiceSampleRate;

            for (int i = 0; i < numSamples; ++i, position += step)
            {
                const auto index = (int) std::floor (position);

                if (index < 1 || index >= length - 2)
                {
                    if (index >= length - 2)
                        break;

                    continue;
                }

                const auto t = (float) (position - index);
                const auto y0 = in[index - 1], y1 = in[index], y2 = in[index + 1], y3 = in[index + 2];
                const auto c1 = 0.5f * (y2 - y0);
                const auto c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
                const auto c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                const auto v = ((c3 * t + c2) * t + c1) * t + y1;

                for (int ch = 0; ch < channels; ++ch)
                    buffer.addSample (ch, startSample + i, v);
            }
        }
    }

    inUse.store (nullptr);
}

} // namespace label::vocal
