#include "isolation/IsolatedPlugin.h"
#include "isolation/SharedMemory.h"
#include <map>
#include <mutex>

namespace label::isolation
{

namespace
{
    std::function<void (IsolatedPlugin&)>& crashListener()
    {
        static std::function<void (IsolatedPlugin&)> listener;
        return listener;
    }

    juce::String randomName (const char* prefix)
    {
        return prefix + juce::String::toHexString (juce::Random().nextInt64()).paddedLeft ('0', 16);
    }

    constexpr int mask = ringSamples - 1;
    constexpr int launchTimeoutMs = 5000, loadTimeoutMs = 60000, requestTimeoutMs = 10000;
}

//==============================================================================
/** One running helper: the process, the pipe to it, the shared block and the wake-up event.
    A crashed helper is replaced by a new HelperProcess, never revived. */
class HelperProcess final : private juce::ChildProcessCoordinator
{
public:
    static std::unique_ptr<HelperProcess> launch (const juce::PluginDescription& d, double sampleRate, int blockSize,
                                                  juce::ValueTree& info, juce::String& error)
    {
        const auto exe = helperExecutable();

        if (! exe.existsAsFile())
        {
            error = "The plugin helper (" + exe.getFileName() + ") is missing from Label's folder.";
            return {};
        }

        std::unique_ptr<HelperProcess> h (new HelperProcess());
        const auto memoryName = randomName ("LabelP"), wakeName = randomName ("LabelW");
        h->memory = SharedMemory::create (memoryName, sharedBytes);
        h->wakeEvent = CrossProcessEvent::create (wakeName);

        if (h->memory == nullptr || h->wakeEvent == nullptr)
        {
            error = "Couldn't set up memory for the plugin helper.";
            return {};
        }

        h->shared = static_cast<Shared*> (h->memory->data());
        h->shared->magicNumber = magic;
        h->shared->versionNumber = version;

        if (! h->launchWorkerProcess (exe, commandLineId, launchTimeoutMs, 0))
        {
            error = "The plugin helper didn't start.";
            return {};
        }

        juce::ValueTree load (ids::request);
        load.setProperty (ids::type, ids::load.toString(), nullptr);
        if (auto xml = d.createXml())
            load.setProperty (ids::description, xml->toString(), nullptr);
        load.setProperty (ids::memory, memoryName, nullptr);
        load.setProperty (ids::wake, wakeName, nullptr);
        load.setProperty (ids::sampleRate, sampleRate, nullptr);
        load.setProperty (ids::blockSize, blockSize, nullptr);

        info = h->request (load, loadTimeoutMs);

        if (! info.isValid())
        {
            error = h->hasDied() ? d.name + " crashed while loading." : d.name + " took too long to load.";
            return {};
        }

        if (info.hasProperty (ids::error))
        {
            error = info[ids::error].toString();
            return {};
        }

        return h;
    }

    ~HelperProcess() override
    {
        killWorkerProcess();
    }

    /** Destroys helpers on a background thread. Saying goodbye to a crashed one can take
        seconds (on Windows JUCE's last message waits for the dead pipe to reconnect), and the
        message thread must never wait for that. */
    static void dispose (std::vector<std::unique_ptr<HelperProcess>> helpers)
    {
        if (helpers.empty())
            return;

        auto doomed = std::make_shared<std::vector<std::unique_ptr<HelperProcess>>> (std::move (helpers));
        juce::Thread::launch ([doomed] { doomed->clear(); });
    }

    /** Sends a request and waits for its reply; an invalid tree if the helper died or didn't
        answer in time. Any thread but the pipe's own. */
    juce::ValueTree request (juce::ValueTree message, int timeoutMs = requestTimeoutMs)
    {
        if (died.load())
            return {};

        auto pending = std::make_shared<Pending>();
        int id;
        {
            const std::scoped_lock lock (pendingLock);
            id = ++lastId;
            waiting[id] = pending;
        }

        message.setProperty (ids::id, id, nullptr);
        const auto sent = sendMessageToWorker (encode (message));
        const auto answered = sent && pending->done.wait (timeoutMs);

        const std::scoped_lock lock (pendingLock);
        waiting.erase (id);
        return answered ? pending->reply : juce::ValueTree();
    }

    void send (juce::ValueTree message)
    {
        if (! died.load())
        {
            message.setProperty (ids::id, 0, nullptr);
            sendMessageToWorker (encode (message));
        }
    }

    bool hasDied() const noexcept               { return died.load(); }
    Shared& sharedBlock() const noexcept        { return *shared; }
    void wake() noexcept                        { wakeEvent->signal(); }

    std::function<void()> onDied;               // called on the pipe's thread

    // Owned by the audio thread (the stand-in's processBlock): Label's counts since prepare.
    std::int64_t position = 0, blocks = 0, midiCount = 0;

private:
    HelperProcess() = default;

    struct Pending
    {
        juce::WaitableEvent done;
        juce::ValueTree reply;
    };

    void handleMessageFromWorker (const juce::MemoryBlock& data) override
    {
        const auto message = decode (data);

        if (! message.hasType (ids::reply))
            return;

        const std::scoped_lock lock (pendingLock);

        if (const auto found = waiting.find ((int) message[ids::id]); found != waiting.end())
        {
            found->second->reply = message;
            found->second->done.signal();
        }
    }

    void handleConnectionLost() override
    {
        if (died.exchange (true))
            return;

        {
            const std::scoped_lock lock (pendingLock);
            for (auto& [id, pending] : waiting)
                pending->done.signal();
        }

        if (onDied)
            onDied();
    }

    std::unique_ptr<SharedMemory> memory;
    std::unique_ptr<CrossProcessEvent> wakeEvent;
    Shared* shared = nullptr;
    std::atomic<bool> died { false };
    std::mutex pendingLock;
    std::map<int, std::shared_ptr<Pending>> waiting;
    int lastId = 0;
};

//==============================================================================
namespace
{
    /** A parameter of the remote plugin. Its value lives here and in the shared block; the
        helper applies it before the next block. Texts are asked of the plugin itself. */
    class RemoteParameter final : public juce::AudioPluginInstance::HostedParameter
    {
    public:
        RemoteParameter (IsolatedPlugin& o, int i, const juce::ValueTree& info)
            : owner (o), index (i),
              id (info[ids::paramId].toString()), name (info[ids::name].toString()), label (info[ids::label].toString()),
              defaultValue ((float) info[ids::defaultValue]), steps ((int) info[ids::steps]),
              discrete ((bool) info[ids::discrete]), boolean ((bool) info[ids::boolean]), automatable ((bool) info[ids::automatable]),
              current ((float) info[ids::value])
        {
        }

        float getValue() const override                         { return current.load(); }

        void setValue (float v) override
        {
            current.store (v);
            if (auto* p = owner.sharedParameter (index))
                p->host.store (v);
        }

        /** The plugin's own window changed it (in the helper). */
        void setFromPlugin (float v)                            { current.store (v); }

        float getDefaultValue() const override                  { return defaultValue; }
        juce::String getName (int maximumLength) const override { return name.substring (0, maximumLength); }
        juce::String getLabel() const override                  { return label; }
        int getNumSteps() const override                        { return steps; }
        bool isDiscrete() const override                        { return discrete; }
        bool isBoolean() const override                         { return boolean; }
        bool isAutomatable() const override                     { return automatable; }
        juce::String getParameterID() const override            { return id; }

        juce::String getText (float v, int maximumLength) const override
        {
            {
                const juce::ScopedLock lock (textLock);
                if (v == textValue && textCached)
                    return text.substring (0, maximumLength);
            }

            const auto t = owner.parameterText (index, v);
            const juce::ScopedLock lock (textLock);
            textValue = v;
            text = t;
            textCached = true;
            return t.substring (0, maximumLength);
        }

        float getValueForText (const juce::String& t) const override    { return owner.parameterValue (index, t); }

    private:
        IsolatedPlugin& owner;
        const int index;
        const juce::String id, name, label;
        const float defaultValue;
        const int steps;
        const bool discrete, boolean, automatable;
        std::atomic<float> current;
        juce::CriticalSection textLock;
        mutable float textValue = 0;
        mutable juce::String text;
        mutable bool textCached = false;
    };

    juce::Result fail (const juce::String& message)     { return juce::Result::fail (message); }
}

juce::AudioProcessor::BusesProperties IsolatedPlugin::busesFor (const juce::ValueTree& info)
{
    {
        BusesProperties buses;
        const auto in = juce::jlimit (0, maxChannels, (int) info[ids::inputs]);
        const auto out = juce::jlimit (0, maxChannels, (int) info[ids::outputs]);

        if (in > 0)
            buses = buses.withInput ("Input", juce::AudioChannelSet::canonicalChannelSet (in), true);

        if (out > 0)
            buses = buses.withOutput ("Output", juce::AudioChannelSet::canonicalChannelSet (out), true);

        return buses;
    }
}

//==============================================================================
std::unique_ptr<IsolatedPlugin> IsolatedPlugin::create (const juce::PluginDescription& d, double sampleRate, int blockSize,
                                                        juce::String& error)
{
    juce::ValueTree info;
    auto helper = HelperProcess::launch (d, sampleRate, blockSize, info, error);

    if (helper == nullptr)
        return {};

    return std::unique_ptr<IsolatedPlugin> (new IsolatedPlugin (d, std::move (helper), info));
}

IsolatedPlugin::IsolatedPlugin (const juce::PluginDescription& d, std::unique_ptr<HelperProcess> h, const juce::ValueTree& info)
    : juce::AudioPluginInstance (busesFor (info)),
      description (d),
      helper (std::move (h))
{
    adopt (info);

    for (int i = 0; i < info.getNumChildren(); ++i)
        addHostedParameter (std::make_unique<RemoteParameter> (*this, i, info.getChild (i)));

    const auto count = (size_t) getParameters().size();
    seenChanges.assign (count, 0);
    seenBegun.assign (count, 0);
    seenEnded.assign (count, 0);

    forAudio.store (helper.get());
    keepState();
    startTimerHz (30);
}

IsolatedPlugin::~IsolatedPlugin()
{
    stopTimer();
    forAudio.store (nullptr);

    if (helper != nullptr && ! helper->hasDied())
        helper.reset(); // a live one says goodbye at once

    if (helper != nullptr)
        dead.push_back (std::move (helper));

    HelperProcess::dispose (std::move (dead));
}

void IsolatedPlugin::adopt (const juce::ValueTree& info)
{
    inputs = juce::jlimit (0, maxChannels, (int) info[ids::inputs]);
    outputs = juce::jlimit (0, maxChannels, (int) info[ids::outputs]);
    midiIn = info[ids::acceptsMidi];
    editor = info[ids::hasEditor];
    tailSeconds = info[ids::tailSeconds];
    pluginLatency = info[ids::latency];
    seenLatency = pluginLatency;
    seenPluginChanges = 0;
    seenDisplayChanges = 0;

    // The helper reports the death; the message thread hears of it.
    helper->onDied = [safe = juce::WeakReference<IsolatedPlugin> (this)]
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (auto* self = safe.get(); self != nullptr && ! self->crashReported)
            {
                self->crashReported = true;
                if (auto& listener = crashListener())
                    listener (*self);
            }
        });
    };
}

bool IsolatedPlugin::hasCrashed() const noexcept
{
    auto* h = forAudio.load();
    return h == nullptr || h->hasDied();
}

label::isolation::Parameter* IsolatedPlugin::sharedParameter (int index) const noexcept
{
    auto* h = forAudio.load();
    return h != nullptr && index >= 0 && index < maxParameters ? &h->sharedBlock().parameters[index] : nullptr;
}

juce::String IsolatedPlugin::parameterText (int index, float value)
{
    juce::ValueTree r (ids::request);
    r.setProperty (ids::type, ids::parameterText.toString(), nullptr);
    r.setProperty (ids::index, index, nullptr);
    r.setProperty (ids::value, value, nullptr);
    const auto reply = helper->request (r, 1000);
    return reply.isValid() ? reply[ids::text].toString() : juce::String (value, 2);
}

float IsolatedPlugin::parameterValue (int index, const juce::String& text)
{
    juce::ValueTree r (ids::request);
    r.setProperty (ids::type, ids::parameterValue.toString(), nullptr);
    r.setProperty (ids::index, index, nullptr);
    r.setProperty (ids::text, text, nullptr);
    const auto reply = helper->request (r, 1000);
    return reply.isValid() ? (float) reply[ids::value] : text.getFloatValue();
}

//==============================================================================
void IsolatedPlugin::prepareToPlay (double sampleRate, int blockSize)
{
    preparedRate = sampleRate;
    preparedBlock = juce::jmax (1, blockSize);
    behind = preparedBlock;

    if (auto* h = forAudio.load(); h != nullptr && ! h->hasDied())
    {
        // The sample and block counts keep running: Tracktion can prepare a plugin again while
        // another graph still plays it (a restart, an export), and counts reset under a block in
        // flight would misplace the audio. The helper just carries on from the newest block.
        juce::ValueTree r (ids::request);
        r.setProperty (ids::type, ids::prepare.toString(), nullptr);
        r.setProperty (ids::sampleRate, sampleRate, nullptr);
        r.setProperty (ids::blockSize, preparedBlock, nullptr);
        if (const auto reply = h->request (r); reply.isValid())
            pluginLatency = reply[ids::latency];
    }

    setLatencySamples (pluginLatency + behind);
}

void IsolatedPlugin::releaseResources()
{
    // Not passed on. Tracktion releases a plugin when one playback graph lets go of it, which
    // can be just after another (an export) has prepared it and started playing it: passed on,
    // that stopped the helper mid-export. The helper serves this plugin alone and is prepared
    // again whenever it's needed; its resources go when the plugin is removed.
}

bool IsolatedPlugin::isBusesLayoutSupported (const BusesLayout& layout) const
{
    // Only the layout the plugin came up with in the helper.
    return layout.getMainInputChannels() == inputs && layout.getMainOutputChannels() == outputs;
}

void IsolatedPlugin::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto* h = forAudio.load (std::memory_order_acquire);
    const auto n = buffer.getNumSamples();

    if (h == nullptr || h->hasDied() || n <= 0 || n > ringSamples / 4)
    {
        buffer.clear();
        midi.clear();
        return;
    }

    auto& s = h->sharedBlock();
    const auto start = h->position;

    // In: this block's audio and MIDI, and the transport at its start.
    for (int ch = 0; ch < juce::jmin (inputs, buffer.getNumChannels()); ++ch)
    {
        const auto* src = buffer.getReadPointer (ch);
        for (int i = 0; i < n; ++i)
            s.in[ch][(start + i) & mask] = src[i];
    }

    auto& block = s.blocks[h->blocks % blockRing];
    block.start = start;
    block.length = n;
    block.midiBegin = h->midiCount;

    for (const auto m : midi)
    {
        if (m.numBytes <= 0 || m.numBytes > (int) sizeof (MidiEvent::data))
            continue;

        auto& e = s.midi[h->midiCount % midiRing];
        e.time = start + m.samplePosition;
        e.size = m.numBytes;
        std::memcpy (e.data, m.data, (size_t) m.numBytes);
        ++h->midiCount;
    }

    block.midiEnd = h->midiCount;
    block.playing = block.recording = block.looping = 0;

    if (auto* playHead = getPlayHead())
    {
        if (const auto pos = playHead->getPosition())
        {
            block.playing = pos->getIsPlaying() ? 1 : 0;
            block.recording = pos->getIsRecording() ? 1 : 0;
            block.looping = pos->getIsLooping() ? 1 : 0;
            block.bpm = pos->getBpm().orFallback (120.0);
            block.ppqPosition = pos->getPpqPosition().orFallback (0.0);
            block.ppqBarStart = pos->getPpqPositionOfLastBarStart().orFallback (0.0);
            block.timeInSamples = pos->getTimeInSamples().orFallback (0);
            const auto sig = pos->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature());
            block.numerator = sig.numerator;
            block.denominator = sig.denominator;
            const auto loop = pos->getLoopPoints().orFallback (juce::AudioPlayHead::LoopPoints());
            block.loopStartPpq = loop.ppqStart;
            block.loopEndPpq = loop.ppqEnd;
        }
    }

    ++h->blocks;
    h->position += n;
    s.blocksWritten.store (h->blocks, std::memory_order_release);
    h->wake();

    // Out: what the helper made one block ago. When rendering, wait for it instead.
    const auto from = start - behind, to = from + n;

    if (isNonRealtime())
    {
        // Rendering (export, freeze): nothing is live, so wait for the helper (a few seconds at
        // most, in case it hangs) rather than leave a gap in the file.
        const auto giveUp = juce::Time::getMillisecondCounter() + 5000;

        while (s.processed.load (std::memory_order_acquire) < to && ! h->hasDied() && juce::Time::getMillisecondCounter() < giveUp)
            juce::Thread::yield();
    }

    const auto ready = s.processed.load (std::memory_order_acquire);
    const auto oldest = ready - (ringSamples / 2);  // older than this may be overwritten already

    if (to > ready && to > 0)
        late.fetch_add (1);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* dest = buffer.getWritePointer (ch);

        for (int i = 0; i < n; ++i)
        {
            const auto at = from + i;
            dest[i] = (ch < outputs && at >= 0 && at < ready && at >= oldest) ? s.out[ch][at & mask] : 0.0f;
        }
    }

    midi.clear();
}

//==============================================================================
void IsolatedPlugin::keepState()
{
    // A copy of the plugin's settings, so a crash never loses them, even before the song saves.
    juce::MemoryBlock unused;
    getStateInformation (unused);
    stateChanged = false;
    ticksSinceKept = 0;
}

void IsolatedPlugin::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto* h = forAudio.load(); h != nullptr && ! h->hasDied())
    {
        juce::ValueTree r (ids::request);
        r.setProperty (ids::type, ids::getState.toString(), nullptr);

        if (const auto reply = h->request (r); reply.isValid() && ! reply.hasProperty (ids::error))
            if (const auto* state = reply[ids::state].getBinaryData())
            {
                const juce::ScopedLock lock (stateLock);
                lastState = *state;
            }
    }

    // A crashed plugin keeps the settings it last reported, so saving the song loses nothing.
    const juce::ScopedLock lock (stateLock);
    dest = lastState;
}

void IsolatedPlugin::setStateInformation (const void* data, int size)
{
    {
        const juce::ScopedLock lock (stateLock);
        lastState = juce::MemoryBlock (data, (size_t) juce::jmax (0, size));
    }

    if (auto* h = forAudio.load(); h != nullptr && ! h->hasDied())
    {
        juce::ValueTree r (ids::request);
        r.setProperty (ids::type, ids::setState.toString(), nullptr);
        r.setProperty (ids::state, juce::MemoryBlock (data, (size_t) juce::jmax (0, size)), nullptr);
        h->request (r);
    }
}

bool IsolatedPlugin::showEditor()
{
    if (! editor || hasCrashed())
        return false;

    juce::ValueTree r (ids::request);
    r.setProperty (ids::type, ids::showEditor.toString(), nullptr);
    const auto reply = helper->request (r);
    return reply.isValid() && ! reply.hasProperty (ids::error);
}

void IsolatedPlugin::crashForTesting()
{
    juce::ValueTree r (ids::request);
    r.setProperty (ids::type, ids::crashForTesting.toString(), nullptr);
    helper->send (r);
}

juce::Result IsolatedPlugin::restart()
{
    JUCE_ASSERT_MESSAGE_THREAD

    juce::ValueTree info;
    juce::String error;
    auto fresh = HelperProcess::launch (description, preparedRate > 0 ? preparedRate : 48000.0,
                                        preparedBlock > 0 ? preparedBlock : 512, info, error);

    if (fresh == nullptr)
        return fail (error);

    if (info.getNumChildren() != getParameters().size() || (int) info[ids::inputs] != inputs || (int) info[ids::outputs] != outputs)
        return fail (description.name + " came back different (another version?). Remove it and add it again.");

    {
        juce::MemoryBlock state;
        {
            const juce::ScopedLock lock (stateLock);
            state = lastState;
        }

        if (! state.isEmpty())
        {
            juce::ValueTree r (ids::request);
            r.setProperty (ids::type, ids::setState.toString(), nullptr);
            r.setProperty (ids::state, state, nullptr);
            fresh->request (r);
        }
    }

    // Where the parameters are now (automation keeps moving them as before).
    auto& s = fresh->sharedBlock();
    for (int i = 0; i < juce::jmin (getParameters().size(), maxParameters); ++i)
    {
        s.parameters[i].host.store (getParameters()[i]->getValue());
        seenChanges[(size_t) i] = seenBegun[(size_t) i] = seenEnded[(size_t) i] = 0;
    }

    if (preparedRate > 0)
    {
        juce::ValueTree r (ids::request);
        r.setProperty (ids::type, ids::prepare.toString(), nullptr);
        r.setProperty (ids::sampleRate, preparedRate, nullptr);
        r.setProperty (ids::blockSize, preparedBlock, nullptr);
        fresh->request (r);
    }

    // The audio thread switches over at its next block; the dead helper stays allocated
    // (it may be mid-block on it), and goes when this plugin does.
    dead.push_back (std::move (helper));
    helper = std::move (fresh);
    adopt (info);
    crashReported = false;
    forAudio.store (helper.get(), std::memory_order_release);
    return juce::Result::ok();
}

void IsolatedPlugin::timerCallback()
{
    auto* h = helper.get();

    if (h == nullptr || h->hasDied())
        return;

    auto& s = h->sharedBlock();

    // The plugin's own window moved a parameter: tell Tracktion (automation recording, the mixer)
    // as if the plugin were here, gestures included.
    // Changes made in the plugin's own window are kept within a couple of seconds.
    if (++ticksSinceKept >= 60 && stateChanged)
        keepState();

    if (const auto changes = s.pluginChanges.load(); changes != seenPluginChanges)
    {
        seenPluginChanges = changes;
        stateChanged = true;
        const auto& params = getParameters();

        for (int i = 0; i < juce::jmin (params.size(), maxParameters); ++i)
        {
            auto& p = s.parameters[i];
            auto* param = static_cast<RemoteParameter*> (params[i]);
            const auto begun = p.gesturesBegun.load(), ended = p.gesturesEnded.load(), changed = p.changes.load();

            if (begun != seenBegun[(size_t) i])
            {
                seenBegun[(size_t) i] = begun;
                param->beginChangeGesture();
            }

            if (changed != seenChanges[(size_t) i])
            {
                seenChanges[(size_t) i] = changed;
                const auto v = p.plugin.load();
                param->setFromPlugin (v);
                param->sendValueChangedMessageToListeners (v);
            }

            if (ended != seenEnded[(size_t) i])
            {
                seenEnded[(size_t) i] = ended;
                param->endChangeGesture();
            }
        }
    }

    if (const auto latency = s.latencySamples.load(); latency != seenLatency)
    {
        seenLatency = pluginLatency = latency;
        setLatencySamples (pluginLatency + behind);
        updateHostDisplay (ChangeDetails().withLatencyChanged (true));
    }

    if (const auto display = s.displayChanges.load(); display != seenDisplayChanges)
    {
        seenDisplayChanges = display;
        stateChanged = true;
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true).withProgramChanged (true));
    }
}

//==============================================================================
juce::String switchKey (const juce::PluginDescription& d)
{
    return d.pluginFormatName + "|" + d.manufacturerName + "|" + d.name;
}

void setCrashListener (std::function<void (IsolatedPlugin&)> listener)
{
    crashListener() = std::move (listener);
}

juce::File helperExecutable()
{
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

   #if JUCE_WINDOWS
    return exe.getSiblingFile ("LabelPluginHost.exe");
   #elif JUCE_MAC
    // Inside the app bundle (Contents/MacOS), or next to a plain executable (the tests).
    for (auto f : { exe.getParentDirectory().getParentDirectory().getChildFile ("Helpers/LabelPluginHost.app/Contents/MacOS/LabelPluginHost"),
                    exe.getSiblingFile ("LabelPluginHost.app/Contents/MacOS/LabelPluginHost") })
        if (f.existsAsFile())
            return f;

    return exe.getSiblingFile ("LabelPluginHost");
   #else
    return exe.getSiblingFile ("LabelPluginHost");
   #endif
}

void install (te::Engine& engine, std::function<bool (const juce::PluginDescription&)> runsInside)
{
    auto& manager = engine.getPluginManager();
    auto inProcess = manager.createPluginInstance;

    manager.createPluginInstance = [inProcess, runsInside] (const juce::PluginDescription& d, double rate, int blockSize,
                                                            juce::String& error) -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (d.pluginFormatName != "VST3" || (runsInside && runsInside (d)) || ! helperExecutable().existsAsFile())
            return inProcess (d, rate, blockSize, error);

        // A plugin that fails or crashes in the helper is never retried inside Label: that's
        // the crash isolation is there to keep out.
        return IsolatedPlugin::create (d, rate, blockSize, error);
    };
}

} // namespace label::isolation
