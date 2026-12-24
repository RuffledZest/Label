#include "isolation/IsolatedPlugin.h"
#include "clap/ClapFormat.h"
#include "isolation/SharedMemory.h"
#include <map>
#include <mutex>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <signal.h>
 #include <sys/wait.h>
#endif

namespace label::isolation
{

namespace
{
    std::function<void (IsolatedPlugin&)>& touchListener()
    {
        static std::function<void (IsolatedPlugin&)> listener;
        return listener;
    }

    std::function<void (IsolatedPlugin&)>& editListener()
    {
        static std::function<void (IsolatedPlugin&)> listener;
        return listener;
    }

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
    constexpr int launchTimeoutMs = 15000, loadTimeoutMs = 60000, requestTimeoutMs = 10000;

    /** Rendering offline, the longest a block waits for the helper. A plugin that renders ahead
        can take a while on one block (Label Vocal waits up to a minute for its phrases); a
        helper slower than this is given up on for the rest of the render. */
    constexpr juce::uint32 offlineWaitMs = 120000;
}

//==============================================================================
/** One running helper: the process, the pipe to it, the shared block and the wake-up event.
    A crashed helper is replaced by a new HelperProcess, never revived. */
/** A helper's process on macOS and Linux, to collect once it ends. An ended child stays in the
    process table (a zombie, `<defunct>`) until its parent collects it with waitpid, and JUCE never
    does: every helper that crashed, was killed, or finished a scan stayed there until Label quit
    (#66). Shared with the thread that collects a crashed helper, which can outlive it. */
struct HelperPid
{
    ~HelperPid()
    {
       #if JUCE_WINDOWS
        if (process != nullptr)
            CloseHandle (process);
       #endif
    }

    /** The helper has answered, so it runs now, and this id is its own. */
    void set (int newPid)
    {
        const std::scoped_lock sl (lock);
        pid = newPid;

       #if JUCE_WINDOWS
        if (process == nullptr && pid > 0)
            process = OpenProcess (SYNCHRONIZE, FALSE, (DWORD) pid);
       #endif
    }

    /** Whether the process has ended; on macOS and Linux it's collected then (also true if there's
        none). */
    bool collectIfEnded()
    {
       #if ! JUCE_WINDOWS
        const std::scoped_lock sl (lock);

        if (pid <= 0)
            return true;

        pid_t state;
        while ((state = ::waitpid (pid, nullptr, WNOHANG)) == -1 && errno == EINTR) {}

        // Ended and now collected; or not our child any more (a host that collects its children
        // itself, as REAPER may for Label Vocal's helpers).
        if (state == pid || (state == -1 && errno == ECHILD))
            pid = 0;

        return pid <= 0;
       #else
        const std::scoped_lock sl (lock);
        return process != nullptr && WaitForSingleObject (process, 0) == WAIT_OBJECT_0;
       #endif
    }

    /** Label is done with the helper: it gets graceMs to quit by itself (it has been told to),
        then is killed; either way it's collected. Its pid is ours until then, so it can't belong
        to another process when it's killed. */
    void endAndCollect (int graceMs)
    {
       #if ! JUCE_WINDOWS
        for (int waited = 0; waited < graceMs; waited += 10)
        {
            if (collectIfEnded())
                return;

            juce::Thread::sleep (10);
        }

        const std::scoped_lock sl (lock);

        if (pid > 0)
        {
            pid_t state;
            while ((state = ::waitpid (pid, nullptr, WNOHANG)) == -1 && errno == EINTR) {}

            if (state == 0)
            {
                ::kill (pid, SIGKILL);
                while (::waitpid (pid, nullptr, 0) == -1 && errno == EINTR) {}
            }

            pid = 0;
        }
       #else
        juce::ignoreUnused (graceMs);
       #endif
    }

    std::mutex lock;
    int pid = 0;
   #if JUCE_WINDOWS
    HANDLE process = nullptr;
   #endif
};

class HelperProcess final : private juce::ChildProcessCoordinator
{
public:
    /** Starts a helper with nothing loaded in it (for scanning). */
    static std::unique_ptr<HelperProcess> start (juce::String& error)
    {
        const auto exe = helperExecutable();

        if (! exe.existsAsFile())
        {
            error = "The plugin helper (" + exe.getFileName() + ") is missing from Label's folder.";
            return {};
        }

        std::unique_ptr<HelperProcess> h (new HelperProcess());

        if (! h->launchWorkerProcess (exe, commandLineId, silenceTimeoutMs, 0) || ! h->greet())
        {
            error = "The plugin helper didn't start.";
            return {};
        }

        return h;
    }

    static std::unique_ptr<HelperProcess> launch (const juce::PluginDescription& d, double sampleRate, int blockSize,
                                                  bool offline, juce::ValueTree& info, juce::String& error)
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

        if (! h->launchWorkerProcess (exe, commandLineId, silenceTimeoutMs, 0) || ! h->greet())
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
        load.setProperty (ids::offline, offline, nullptr);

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
        killWorkerProcess();         // tells it to quit (on macOS and Linux it hears that on its message thread)

       #if ! JUCE_WINDOWS
        // Collected off this thread (often the message thread: a plugin removed from a song), so
        // nothing waits for it to quit.
        if (processId() > 0)
            juce::Thread::launch ([child = child] { child->endAndCollect (1000); });
       #endif
    }

    /** The helper's process id, for collecting it once it ends (Windows needs no collecting); 0
        before it answered. */
    int processId() const
    {
        const std::scoped_lock sl (child->lock);
        return child->pid;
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
    juce::ValueTree request (juce::ValueTree message, int timeoutMs = requestTimeoutMs,
                             const std::function<bool()>& giveUp = {})
    {
        noticeIfEnded();  // writing to one that has ended would wait for it to connect again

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
        const auto sent = sendOne (message);
        auto answered = false;

        // In slices, so the caller can stop waiting (a scan the user cancelled), and so does this
        // when the helper has ended.
        if (sent)
            for (auto left = timeoutMs; left > 0 && ! answered && ! (giveUp != nullptr && giveUp()); left -= 50)
            {
                answered = pending->done.wait (juce::jmin (50, left));
                if (! answered)
                    noticeIfEnded();
            }

        const std::scoped_lock lock (pendingLock);
        waiting.erase (id);
        return answered ? pending->reply : juce::ValueTree();
    }

    void send (juce::ValueTree message)
    {
        if (! died.load())
        {
            message.setProperty (ids::id, 0, nullptr);
            sendOne (message);
        }
    }

    /** One message at a time: JUCE lets threads write to the pipe at once, and on macOS and Linux
        a pipe takes only a few hundred bytes in one piece, so two messages' bytes could interleave
        and the helper could read neither (the voice helper had this: VoiceHost.cpp's ask). */
    bool sendOne (const juce::ValueTree& message)
    {
        const auto data = encode (message);
        const std::scoped_lock lock (sendLock);
        return sendMessageToWorker (data);
    }

    bool hasDied() const noexcept               { return died.load(); }

    /** Asks the system whether the helper has ended. The pipe tells late or never: on Windows JUCE
        first waits for the helper to connect again, for as long as the silence it allows; on macOS
        and Linux the pipe doesn't break at all. */
    void noticeIfEnded()
    {
        if (! died.load() && processId() > 0 && child->collectIfEnded())
            handleConnectionLost();
    }

    Shared& sharedBlock() const noexcept        { return *shared; }
    void wake() noexcept                        { wakeEvent->signal(); }

    std::function<void()> onDied;               // called on the pipe's thread

    // Owned by the audio thread (the stand-in's processBlock): Label's counts since prepare.
    std::int64_t position = 0, blocks = 0, midiCount = 0, midiOutRead = 0, paramCount = 0;
    // How many of Label's sets of each parameter this helper was sent (sized before the audio
    // thread first uses it).
    std::vector<std::uint32_t> sent;
    std::uint32_t sentVersion = 0;

private:
    HelperProcess() = default;

    /** Asks the fresh helper for its process id. False if it didn't answer. */
    bool greet()
    {
        juce::ValueTree hello (ids::request);
        hello.setProperty (ids::type, ids::hello.toString(), nullptr);
        const auto answer = request (hello, launchTimeoutMs);

        if (! answer.isValid())
            return false;

        child->set ((int) answer[ids::pid]);
        return true;
    }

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

       #if ! JUCE_WINDOWS
        // It crashed or was killed (or Label is letting it go): collect it once it has ended, so
        // no zombie is left while its plugin stays in the song. A helper still running after 10 s
        // (hung) is left to the destructor.
        juce::Thread::launch ([child = child]
        {
            for (int i = 0; i < 100 && ! child->collectIfEnded(); ++i)
                juce::Thread::sleep (100);
        });
       #endif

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
    std::shared_ptr<HelperPid> child = std::make_shared<HelperPid>();
    std::mutex sendLock;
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
            owner.wantValue (index, v);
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
    auto helper = HelperProcess::launch (d, sampleRate, blockSize, false, info, error);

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

    // The helper has the plugin's own values: nothing to send until Label sets one.
    numWanted = juce::jmin (getParameters().size(), maxParameters);
    wanted = std::make_unique<std::atomic<float>[]> ((size_t) juce::jmax (1, numWanted));
    wantedSets = std::make_unique<std::atomic<std::uint32_t>[]> ((size_t) juce::jmax (1, numWanted));
    helper->sent.assign ((size_t) numWanted, 0);
    for (int i = 0; i < numWanted; ++i)
    {
        wanted[(size_t) i].store (getParameters()[i]->getValue());
        wantedSets[(size_t) i].store (0);
    }

    const auto count = (size_t) getParameters().size();
    seenChanges.assign (count, 0);
    gestures.assign (count, {});

    forAudio.store (helper.get());
    keepState();
    startTimerHz (30);
}

IsolatedPlugin::~IsolatedPlugin()
{
    stopTimer();
    forAudio.store (nullptr);

    if (helper != nullptr)
        helper->noticeIfEnded();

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
    midiOut = info[ids::producesMidi];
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
                self->closeOpenGestures();
                if (auto& listener = crashListener())
                    listener (*self);
            }
        });
    };
}

float IsolatedPlugin::load() const noexcept
{
    auto* h = forAudio.load();
    return h == nullptr || h->hasDied() ? 0.0f : h->sharedBlock().load.load (std::memory_order_relaxed);
}

bool IsolatedPlugin::hasCrashed() const noexcept
{
    auto* h = forAudio.load();
    return h == nullptr || h->hasDied();
}

void IsolatedPlugin::wantValue (int index, float value) noexcept
{
    if (wanted != nullptr && juce::isPositiveAndBelow (index, numWanted))
    {
        wanted[(size_t) index].store (value, std::memory_order_relaxed);
        wantedSets[(size_t) index].fetch_add (1, std::memory_order_release);
        wantedVersion.fetch_add (1, std::memory_order_release);
    }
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

    // Parameters Label changed since the last block (automation moves them before each short
    // piece Tracktion splits an automated block into): applied by the helper before this block.
    block.paramBegin = h->paramCount;

    if (const auto version = wantedVersion.load (std::memory_order_acquire); version != h->sentVersion)
    {
        h->sentVersion = version;

        for (int i = 0; i < juce::jmin (numWanted, (int) h->sent.size()); ++i)
        {
            if (const auto sets = wantedSets[(size_t) i].load (std::memory_order_acquire); sets != h->sent[(size_t) i])
            {
                auto& change = s.paramChanges[h->paramCount % paramRing];
                change.index = i;
                change.value = wanted[(size_t) i].load (std::memory_order_relaxed);
                ++h->paramCount;
                h->sent[(size_t) i] = sets;
            }
        }
    }

    block.paramEnd = h->paramCount;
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

    if (isNonRealtime() && ! offlineGaveUp.load())
    {
        // Rendering (export, freeze): nothing is live, so wait for the helper rather than leave a
        // gap in the file. Spin briefly (most blocks take far less than a millisecond), then sleep.
        const auto began = juce::Time::getMillisecondCounter();
        auto waited = 0u;

        while (s.processed.load (std::memory_order_acquire) < to && ! h->hasDied() && waited < offlineWaitMs)
        {
            if (waited < 20)
                juce::Thread::yield();
            else
                juce::Thread::sleep (1);

            waited = juce::Time::getMillisecondCounter() - began;
        }

        if (s.processed.load (std::memory_order_acquire) < to && ! h->hasDied())
            offlineGaveUp = true;   // hung: the rest of this render plays what it has, as live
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

    // MIDI it sent out over the same stretch (one block behind, like its audio). Events from a
    // late block land at the start of this one rather than going missing (a lost note-off hangs).
    if (midiOut)
    {
        const auto written = s.midiOutWritten.load (std::memory_order_acquire);

        if (written - h->midiOutRead > midiRing)
            h->midiOutRead = written - midiRing;

        for (; h->midiOutRead < written; ++h->midiOutRead)
        {
            const auto& e = s.midiOut[h->midiOutRead % midiRing];

            if (e.time >= to)
                break;

            midi.addEvent (e.data, e.size, (int) juce::jlimit<std::int64_t> (0, n - 1, e.time - from));
        }
    }
}

//==============================================================================
void IsolatedPlugin::keepState()
{
    // A copy of the plugin's settings, so a crash never loses them, even before the song saves.
    juce::MemoryBlock kept;
    getStateInformation (kept);

    if (settledStale || ! settledKnown)
    {
        settled = std::move (kept);
        settledKnown = true;
        settledStale = false;
    }

    stateChanged = false;
    ticksSinceKept = 0;
}

juce::MemoryBlock IsolatedPlugin::settledState()
{
    if (settledStale || ! settledKnown)
        keepState();

    return settled;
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

    // Settings Label gives it are its settled ones (a song opening, a preset, undo).
    settled = juce::MemoryBlock (data, (size_t) juce::jmax (0, size));
    settledKnown = true;
    settledStale = false;

    if (auto* h = forAudio.load(); h != nullptr && ! h->hasDied())
    {
        juce::ValueTree r (ids::request);
        r.setProperty (ids::type, ids::setState.toString(), nullptr);
        r.setProperty (ids::state, juce::MemoryBlock (data, (size_t) juce::jmax (0, size)), nullptr);
        h->request (r);

        // The helper reported every parameter's new value before answering: take them in now,
        // so the timer doesn't count them as the user moving every control.
        takeReportedValues (*h);
    }
}

void IsolatedPlugin::takeReportedValues (HelperProcess& h)
{
    auto& s = h.sharedBlock();
    const auto& params = getParameters();
    seenPluginChanges = s.pluginChanges.load();
    seenSettingsChanges = s.settingsChanges.load(); // it took in what Label gave it: no edit

    for (int i = 0; i < juce::jmin (params.size(), maxParameters); ++i)
    {
        auto& p = s.parameters[i];

        if (const auto changed = p.changes.load(); changed != seenChanges[(size_t) i])
        {
            seenChanges[(size_t) i] = changed;
            const auto v = p.plugin.load();
            auto* param = static_cast<RemoteParameter*> (params[i]);
            param->setFromPlugin (v);
            param->sendValueChangedMessageToListeners (v);
        }
    }
}

void IsolatedPlugin::setNonRealtime (bool offline) noexcept
{
    const auto changed = offline != isNonRealtime();
    AudioPluginInstance::setNonRealtime (offline);

    if (offline)
        offlineGaveUp = false;  // a new render: worth waiting for again

    if (! changed)
        return;

    // Answered once the plugin in the helper knows, so it hears it before the render's first block.
    // A helper that died learns it when it is restarted (load carries the flag).
    if (auto* h = forAudio.load(); h != nullptr && ! h->hasDied())
    {
        juce::ValueTree r (ids::request);
        r.setProperty (ids::type, ids::setOffline.toString(), nullptr);
        r.setProperty (ids::offline, offline, nullptr);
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

int IsolatedPlugin::helperProcessId() const
{
    return helper != nullptr ? helper->processId() : 0;
}

void IsolatedPlugin::crashForTesting()
{
    juce::ValueTree r (ids::request);
    r.setProperty (ids::type, ids::crashForTesting.toString(), nullptr);
    helper->send (r);
}

void IsolatedPlugin::editForTesting (int parameter, float value)
{
    juce::ValueTree r (ids::request);
    r.setProperty (ids::type, ids::editForTesting.toString(), nullptr);
    r.setProperty (ids::index, parameter, nullptr);
    r.setProperty (ids::value, value, nullptr);
    helper->send (r);
}

juce::Result IsolatedPlugin::restart()
{
    JUCE_ASSERT_MESSAGE_THREAD

    juce::ValueTree info;
    juce::String error;
    auto fresh = HelperProcess::launch (description, preparedRate > 0 ? preparedRate : 48000.0,
                                        preparedBlock > 0 ? preparedBlock : 512, isNonRealtime(), info, error);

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

    // Where the parameters are now (automation keeps moving them as before): the fresh helper
    // is sent every value with its first block.
    auto& s = fresh->sharedBlock();
    for (int i = 0; i < juce::jmin (getParameters().size(), maxParameters); ++i)
    {
        s.parameters[i].host.store (getParameters()[i]->getValue());
        seenChanges[(size_t) i] = 0;
    }

    closeOpenGestures();
    seenSettingsChanges = 0;

    // Where each one is now, the plugin's own changes included (else a resend would undo them),
    // sent to the fresh helper with its first block (its counts are all behind).
    fresh->sent.assign ((size_t) numWanted, 0);
    for (int i = 0; i < numWanted; ++i)
    {
        wanted[(size_t) i].store (getParameters()[i]->getValue(), std::memory_order_relaxed);
        fresh->sent[(size_t) i] = wantedSets[(size_t) i].load() - 1;
    }

    fresh->sentVersion = wantedVersion.load() - 1;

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

void IsolatedPlugin::closeOpenGestures()
{
    const auto& params = getParameters();

    for (size_t i = 0; i < gestures.size() && i < (size_t) params.size(); ++i)
        if (gestures[i].reset())
            params[(int) i]->endChangeGesture();
}

void IsolatedPlugin::timerCallback()
{
    if (helper != nullptr)
        helper->noticeIfEnded();

    auto* h = helper.get();

    if (h == nullptr || h->hasDied())
        return;

    auto& s = h->sharedBlock();

    // The plugin's own window moved a parameter: tell Tracktion (automation recording, the mixer)
    // as if the plugin were here, gestures included.
    // Changes made in the plugin's own window are kept within a couple of seconds.
    if (++ticksSinceKept >= 60 && stateChanged)
        keepState();

    // Whoever asked for them (this, or a save in between), the song has something new to keep.
    if (editedInWindow && ! settledStale)
    {
        editedInWindow = false;
        if (auto& listener = editListener())
            listener (*this);
    }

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

            const auto steps = gestures[(size_t) i].step (begun, ended);

            if (steps.endFirst)
                param->endChangeGesture();

            // The user began moving it in the plugin's window: an edit, and a lane to offer.
            if (steps.begin)
            {
                param->beginChangeGesture();
                settledStale = true;

                if (std::exchange (lastTouched, i) != i)
                    if (auto& listener = touchListener())
                        listener (*this);
            }

            if (changed != seenChanges[(size_t) i])
            {
                seenChanges[(size_t) i] = changed;
                const auto v = p.plugin.load();
                param->setFromPlugin (v);
                param->sendValueChangedMessageToListeners (v);
            }

            if (steps.endFirst || steps.endAfter)
                settledStale = editedInWindow = true;

            if (steps.endAfter)
                param->endChangeGesture();
        }
    }

    if (const auto latency = s.latencySamples.load(); latency != seenLatency)
    {
        seenLatency = pluginLatency = latency;
        setLatencySamples (pluginLatency + behind);
        updateHostDisplay (ChangeDetails().withLatencyChanged (true));
    }

    if (const auto settings = s.settingsChanges.load(); settings != seenSettingsChanges)
    {
        seenSettingsChanges = settings;
        stateChanged = true;
        settledStale = editedInWindow = true;
    }

    if (const auto display = s.displayChanges.load(); display != seenDisplayChanges)
    {
        seenDisplayChanges = display;
        stateChanged = true;
        settledStale = editedInWindow = true; // a preset or program it loaded itself
        updateHostDisplay (ChangeDetails().withParameterInfoChanged (true).withProgramChanged (true));
    }
}

//==============================================================================
bool isIsolatedFormat (const juce::String& formatName)
{
   #if JUCE_MAC
    // Audio Units (juce::AudioUnitPluginFormat's name): scanned and run in the helper like the others.
    if (formatName == "AudioUnit")
        return true;
   #endif

    return formatName == "VST3" || formatName == clap::ClapPluginFormat::formatName;
}

juce::String switchKey (const juce::PluginDescription& d)
{
    return d.pluginFormatName + "|" + d.manufacturerName + "|" + d.name;
}

void setTouchListener (std::function<void (IsolatedPlugin&)> listener)
{
    touchListener() = std::move (listener);
}

void setEditListener (std::function<void (IsolatedPlugin&)> listener)
{
    editListener() = std::move (listener);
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

//==============================================================================
namespace
{
    void retire (std::unique_ptr<HelperProcess>& helper)
    {
        if (helper == nullptr)
            return;

        std::vector<std::unique_ptr<HelperProcess>> doomed;
        doomed.push_back (std::move (helper));
        HelperProcess::dispose (std::move (doomed));
    }
}

HelperScanner::HelperScanner (FailureCallback callback, int timeout)
    : onFailed (std::move (callback)), timeoutMs (timeout)
{
}

HelperScanner::~HelperScanner()
{
    retire (helper);
}

bool HelperScanner::findPluginTypesFor (juce::AudioPluginFormat& format, juce::OwnedArray<juce::PluginDescription>& result,
                                        const juce::String& file)
{
    if (! isIsolatedFormat (format.getName()) || ! helperExecutable().existsAsFile())
    {
        format.findAllTypesForFile (result, file);
        return true;
    }

    // A file for VST3 and CLAP; an identifier for an Audio Unit ("AudioUnit:Effects/aufx,dely,appl").
    const auto name = juce::File::isAbsolutePath (file) ? juce::File (file).getFileNameWithoutExtension() : file;
    juce::String reason;

    for (int attempt = 0; attempt < 2 && ! givingUp(); ++attempt)
    {
        if (helper != nullptr && helper->hasDied())
        {
            retire (helper);
        }

        if (helper == nullptr)
        {
            juce::String error;
            helper = HelperProcess::start (error);

            if (helper == nullptr)
            {
                // Can't check it safely now; don't blocklist it for that.
                if (onFailed)
                    onFailed (file, error);

                return true;
            }
        }

        juce::ValueTree scan (ids::request);
        scan.setProperty (ids::type, ids::scan.toString(), nullptr);
        scan.setProperty (ids::format, format.getName(), nullptr);
        scan.setProperty (ids::file, file, nullptr);

        const auto reply = helper->request (scan, timeoutMs, [this] { return givingUp(); });

        if (reply.isValid())
        {
            for (const auto& item : reply)
            {
                juce::PluginDescription d;

                if (auto xml = juce::parseXML (item[ids::description].toString()); xml != nullptr && d.loadFromXml (*xml))
                {
                    d.lastInfoUpdateTime = juce::Time::getCurrentTime();
                    result.add (new juce::PluginDescription (d));
                }
            }

            return true;
        }

        if (givingUp())
            break;

        if (! helper->hasDied())
        {
            // Hung: no second chance (it would hang again, and the user waits each time).
            reason = name + " didn't finish loading within " + juce::String (timeoutMs / 1000) + " seconds.";
            retire (helper);
            break;
        }

        reason = name + " crashed while being checked.";
    }

    if (givingUp())
    {
        // Cancelled, not failed: stop the helper, but don't hold the file against the plugin.
        retire (helper);
        return true;
    }

    if (onFailed)
        onFailed (file, reason);

    return false;
}

void HelperScanner::scanFinished()
{
    retire (helper);
}

//==============================================================================
void install (te::Engine& engine, std::function<bool (const juce::PluginDescription&)> runsInside)
{
    auto& manager = engine.getPluginManager();

    // CLAP, which neither JUCE nor Tracktion knows: from here on it's a format like VST3.
    const auto formats = manager.pluginFormatManager.getFormats();

    if (std::none_of (formats.begin(), formats.end(), [] (auto* f) { return f->getName() == clap::ClapPluginFormat::formatName; }))
        manager.pluginFormatManager.addFormat (std::make_unique<clap::ClapPluginFormat>());

    auto inProcess = manager.createPluginInstance;

    manager.createPluginInstance = [inProcess, runsInside] (const juce::PluginDescription& d, double rate, int blockSize,
                                                            juce::String& error) -> std::unique_ptr<juce::AudioPluginInstance>
    {
        if (! isIsolatedFormat (d.pluginFormatName) || (runsInside && runsInside (d)) || ! helperExecutable().existsAsFile())
            return inProcess (d, rate, blockSize, error);

        // A plugin that fails or crashes in the helper is never retried inside Label: that's
        // the crash isolation is there to keep out.
        return IsolatedPlugin::create (d, rate, blockSize, error);
    };
}

} // namespace label::isolation
