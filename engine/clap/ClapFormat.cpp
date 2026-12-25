#include "clap/ClapFormat.h"
#include "clap/ClapHostView.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <clap/clap.h>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif JUCE_LINUX || JUCE_BSD
 #include <poll.h>
#endif


namespace label::clap
{

namespace
{
    //==============================================================================
    /** One loaded .clap file. Its entry's init/deinit run once per load, shared by every plugin
        made from the file (CLAP asks hosts to pair them and not to repeat them). */
    class Module
    {
    public:
        static std::shared_ptr<Module> open (const juce::File& file, juce::String& error)
        {
            static std::mutex lock;
            static std::map<juce::String, std::weak_ptr<Module>> loaded;

            const std::scoped_lock scoped (lock);
            const auto key = file.getFullPathName();

            if (auto existing = loaded[key].lock())
                return existing;

            auto m = std::shared_ptr<Module> (new Module (file));

            if (! m->library.open (binaryOf (file).getFullPathName()))
            {
                error = file.getFileNameWithoutExtension() + " couldn't be loaded.";
                return {};
            }

            m->entry = static_cast<const clap_plugin_entry_t*> (m->library.getFunction ("clap_entry"));

            if (m->entry == nullptr || ! clap_version_is_compatible (m->entry->clap_version))
            {
                error = file.getFileNameWithoutExtension() + " isn't a CLAP plugin this version of Label understands.";
                m->entry = nullptr;
                return {};
            }

            if (! m->entry->init (file.getFullPathName().toRawUTF8()))
            {
                error = file.getFileNameWithoutExtension() + " didn't start.";
                m->entry = nullptr;
                return {};
            }

            m->factory = static_cast<const clap_plugin_factory_t*> (m->entry->get_factory (CLAP_PLUGIN_FACTORY_ID));

            if (m->factory == nullptr)
            {
                error = file.getFileNameWithoutExtension() + " has no plugins in it.";
                return {};
            }

            loaded[key] = m;
            return m;
        }

        ~Module()
        {
            if (entry != nullptr)
                entry->deinit();
        }

        const clap_plugin_factory_t* factory = nullptr;
        const juce::File file;

    private:
        explicit Module (const juce::File& f) : file (f) {}

        /** The code itself: the file on Windows and Linux, inside the bundle on macOS. */
        static juce::File binaryOf (const juce::File& f)
        {
           #if JUCE_MAC
            if (f.isDirectory())
                return f.getChildFile ("Contents/MacOS").getChildFile (f.getFileNameWithoutExtension());
           #endif
            return f;
        }

        juce::DynamicLibrary library;
        const clap_plugin_entry_t* entry = nullptr;
    };

    bool hasFeature (const clap_plugin_descriptor_t& d, const char* feature)
    {
        if (d.features != nullptr)
            for (auto f = d.features; *f != nullptr; ++f)
                if (std::strcmp (*f, feature) == 0)
                    return true;

        return false;
    }

    int idHash (const char* id)     { return juce::String::fromUTF8 (id).hashCode(); }

    juce::PluginDescription describe (const clap_plugin_descriptor_t& d, const juce::File& file)
    {
        juce::PluginDescription p;
        p.name = juce::String::fromUTF8 (d.name);
        p.descriptiveName = juce::String::fromUTF8 (d.description != nullptr ? d.description : "");
        p.pluginFormatName = ClapPluginFormat::formatName;
        p.manufacturerName = juce::String::fromUTF8 (d.vendor != nullptr ? d.vendor : "");
        p.version = juce::String::fromUTF8 (d.version != nullptr ? d.version : "");
        p.fileOrIdentifier = file.getFullPathName();
        p.lastFileModTime = file.getLastModificationTime();
        p.lastInfoUpdateTime = juce::Time::getCurrentTime();
        // CLAP names a plugin by a string ("com.u-he.diva"); JUCE by a number.
        p.uniqueId = p.deprecatedUid = idHash (d.id);
        p.isInstrument = hasFeature (d, CLAP_PLUGIN_FEATURE_INSTRUMENT);
        p.category = p.isInstrument ? "Instrument"
                   : hasFeature (d, CLAP_PLUGIN_FEATURE_NOTE_EFFECT) ? "Note effect" : "Effect";
        p.numInputChannels = p.isInstrument ? 0 : 2;  // what most are; the real ports come with the instance
        p.numOutputChannels = 2;
        return p;
    }

    const clap_plugin_descriptor_t* findDescriptor (const Module& m, const juce::PluginDescription& d)
    {
        const auto count = m.factory->get_plugin_count (m.factory);

        for (uint32_t i = 0; i < count; ++i)
            if (auto* desc = m.factory->get_plugin_descriptor (m.factory, i); desc != nullptr && idHash (desc->id) == d.uniqueId)
                return desc;

        for (uint32_t i = 0; i < count; ++i)
            if (auto* desc = m.factory->get_plugin_descriptor (m.factory, i); desc != nullptr && d.name == juce::String::fromUTF8 (desc->name))
                return desc;

        return nullptr;
    }

    bool onMessageThread()
    {
        auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        return mm != nullptr && mm->isThisTheMessageThread();
    }

    // Set while the host calls the plugin's audio-thread functions from elsewhere (stopping
    // processing before deactivating, which happens on the message thread here).
    thread_local bool inAudioCall = false;

    const char* windowApi()
    {
       #if JUCE_WINDOWS
        return CLAP_WINDOW_API_WIN32;
       #elif JUCE_MAC
        return CLAP_WINDOW_API_COCOA;
       #else
        return CLAP_WINDOW_API_X11;
       #endif
    }

    //==============================================================================
    /** Events the host sends a plugin in one process call: copied into a block reserved when the
        plugin is activated, so the audio thread never allocates. */
    class InputEvents
    {
    public:
        InputEvents()
        {
            list.ctx = this;
            list.size = [] (const clap_input_events_t* l) { return (uint32_t) static_cast<InputEvents*> (l->ctx)->events.size(); };
            list.get = [] (const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t*
            {
                auto& e = static_cast<InputEvents*> (l->ctx)->events;
                return i < e.size() ? e[i] : nullptr;
            };
        }

        void reserve (size_t bytes, size_t count)
        {
            arena.assign (bytes, 0);
            events.reserve (count);
        }

        void clear() noexcept       { used = 0; events.clear(); }

        bool push (const clap_event_header_t& e) noexcept
        {
            const auto size = ((size_t) e.size + 7) & ~(size_t) 7;

            if (used + size > arena.size() || events.size() == events.capacity())
                return false;

            auto* at = arena.data() + used;
            std::memcpy (at, &e, e.size);
            events.push_back (reinterpret_cast<const clap_event_header_t*> (at));
            used += size;
            return true;
        }

        clap_input_events_t list {};

    private:
        std::vector<unsigned char> arena;
        std::vector<const clap_event_header_t*> events;
        size_t used = 0;
    };

    clap_event_header_t header (uint16_t type, uint32_t size, uint32_t time)
    {
        clap_event_header_t h {};
        h.size = size;
        h.time = time;
        h.space_id = CLAP_CORE_EVENT_SPACE_ID;
        h.type = type;
        return h;
    }
}

//==============================================================================
class ClapInstance;

/** A parameter: CLAP's plain value and range, seen by JUCE as 0..1. Label's changes reach the
    plugin in its next process call (or a flush while it isn't running). */
class ClapParameter final : public juce::AudioPluginInstance::HostedParameter
{
public:
    ClapParameter (ClapInstance& o, const clap_param_info_t& i, double value)
        : owner (o), info (i), current ((float) toNormal (value))
    {
    }

    float getValue() const override                         { return current.load(); }

    void setValue (float v) override
    {
        current.store (v);
        pending.store (true, std::memory_order_release);
        requestFlush();
    }

    /** The plugin changed it (its window, a preset). */
    void setFromPlugin (double plain)
    {
        const auto v = (float) toNormal (plain);

        if (v != current.load())
        {
            current.store (v);
            sendValueChangedMessageToListeners (v);
        }
    }

    float getDefaultValue() const override                  { return (float) toNormal (info.default_value); }
    juce::String getName (int maximumLength) const override { return juce::String::fromUTF8 (info.name).substring (0, maximumLength); }
    juce::String getLabel() const override                  { return {}; }
    juce::String getParameterID() const override            { return juce::String (info.id); }
    bool isDiscrete() const override                        { return stepped(); }
    bool isBoolean() const override                         { return stepped() && info.max_value - info.min_value == 1.0; }
    bool isAutomatable() const override                     { return (info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0; }

    int getNumSteps() const override
    {
        return stepped() ? juce::jmax (2, (int) std::round (info.max_value - info.min_value) + 1)
                         : juce::AudioProcessor::getDefaultNumParameterSteps();
    }

    juce::String getText (float normal, int maximumLength) const override;
    float getValueForText (const juce::String&) const override;

    double toPlain (double normal) const    { return info.min_value + normal * (info.max_value - info.min_value); }
    double toNormal (double plain) const
    {
        const auto range = info.max_value - info.min_value;
        return range > 0 ? juce::jlimit (0.0, 1.0, (plain - info.min_value) / range) : 0.0;
    }

    /** The value to send, once, if Label changed it since the last call. */
    bool takePending (double& plain) noexcept
    {
        if (! pending.exchange (false, std::memory_order_acquire))
            return false;

        plain = toPlain (current.load());
        if (stepped())
            plain = std::round (plain);
        return true;
    }

    const clap_param_info_t info;

private:
    bool stepped() const                    { return (info.flags & CLAP_PARAM_IS_STEPPED) != 0; }
    void requestFlush();

    ClapInstance& owner;
    std::atomic<float> current;
    std::atomic<bool> pending { false };
};

//==============================================================================
/** The host side CLAP plugins talk to: made before the plugin (it must outlive it), pointing at
    the instance once there is one. */
struct HostContext
{
    HostContext()
    {
        host.clap_version = CLAP_VERSION;
        host.host_data = this;
        host.name = "Label";
        host.vendor = "Label";
        host.url = "";
        host.version = "1";
        host.get_extension = getExtension;
        host.request_restart = [] (const clap_host_t* h) { from (h)->request (from (h)->restartRequested); };
        host.request_process = [] (const clap_host_t*) {};  // Label processes every block anyway
        host.request_callback = [] (const clap_host_t* h) { from (h)->request (from (h)->callbackRequested); };
    }

    static HostContext* from (const clap_host_t* h)  { return static_cast<HostContext*> (h->host_data); }
    static const void* CLAP_ABI getExtension (const clap_host_t*, const char* id);

    void request (std::atomic<bool>& flag);

    //==============================================================================
    // Timers and file descriptors the plugin asks for (timer-support, posix-fd-support). Kept
    // here rather than on ClapInstance: plugins often set up their event loop in init(), which
    // runs before the ClapInstance exists, and a refused request there left e.g. Surge XT's
    // window black on Linux. Message thread only; the plugin's callbacks are looked up when
    // they fire, which is after init() has returned.
    bool registerTimer (uint32_t ms, clap_id& id)
    {
        id = nextTimer++;
        auto t = std::make_unique<PluginTimer> (*this, id);
        t->startTimer ((int) juce::jmax<uint32_t> (1, ms));
        timers[id] = std::move (t);
        return true;
    }

    bool unregisterTimer (clap_id id)   { return timers.erase (id) > 0; }

   #if JUCE_LINUX || JUCE_BSD
    bool registerFd (int fd, clap_posix_fd_flags_t flags)
    {
        if (fd < 0)
            return false;

        short events = 0;
        if ((flags & CLAP_POSIX_FD_READ) != 0)   events |= POLLIN;
        if ((flags & CLAP_POSIX_FD_WRITE) != 0)  events |= POLLOUT;
        if ((flags & CLAP_POSIX_FD_ERROR) != 0)  events |= POLLERR;

        unregisterFd (fd);
        juce::LinuxEventLoop::registerFdCallback (fd, [this, flags] (int ready)
        {
            if (auto* ext = pluginExtension<clap_plugin_posix_fd_support_t> (CLAP_EXT_POSIX_FD_SUPPORT))
                ext->on_fd (plugin, ready, flags);
        }, events);
        fds[fd] = flags;
        return true;
    }

    bool modifyFd (int fd, clap_posix_fd_flags_t flags)  { return fds.count (fd) > 0 && registerFd (fd, flags); }

    bool unregisterFd (int fd)
    {
        if (fds.erase (fd) == 0)
            return false;

        juce::LinuxEventLoop::unregisterFdCallback (fd);
        return true;
    }
   #endif

    /** Before the plugin is destroyed: no more callbacks into it. */
    void stopCallbacks()
    {
        timers.clear();
       #if JUCE_LINUX || JUCE_BSD
        for (const auto& [fd, flags] : fds)
            juce::LinuxEventLoop::unregisterFdCallback (fd);
        fds.clear();
       #endif
    }

    ~HostContext()  { stopCallbacks(); }

    clap_host_t host {};
    const clap_plugin_t* plugin = nullptr;   // set as soon as the plugin is created
    std::atomic<ClapInstance*> owner { nullptr };
    std::atomic<bool> restartRequested { false }, callbackRequested { false }, flushRequested { false },
                      rescanRequested { false }, resizeRequested { false }, dirty { false };
    std::atomic<uint32_t> requestedWidth { 0 }, requestedHeight { 0 };
    std::atomic<std::thread::id> audioThread {};

private:
    template <typename T>
    const T* pluginExtension (const char* id) const
    {
        return plugin != nullptr ? static_cast<const T*> (plugin->get_extension (plugin, id)) : nullptr;
    }

    class PluginTimer final : public juce::Timer
    {
    public:
        PluginTimer (HostContext& c, clap_id i) : context (c), id (i) {}

        void timerCallback() override
        {
            if (auto* ext = context.pluginExtension<clap_plugin_timer_support_t> (CLAP_EXT_TIMER_SUPPORT))
                ext->on_timer (context.plugin, id);
        }

    private:
        HostContext& context;
        const clap_id id;
    };

    std::map<clap_id, std::unique_ptr<PluginTimer>> timers;
    clap_id nextTimer = 1;
   #if JUCE_LINUX || JUCE_BSD
    std::map<int, clap_posix_fd_flags_t> fds;
   #endif
};

//==============================================================================
class ClapInstance final : public juce::AudioPluginInstance,
                           private juce::AsyncUpdater
{
public:
    ClapInstance (std::shared_ptr<Module> m, std::unique_ptr<HostContext> context, const clap_plugin_t* p,
                  const juce::PluginDescription& d, const BusesProperties& buses)
        : AudioPluginInstance (buses), module (std::move (m)), hostContext (std::move (context)), plugin (p), description (d)
    {
        params = extension<clap_plugin_params_t> (CLAP_EXT_PARAMS);
        audioPorts = extension<clap_plugin_audio_ports_t> (CLAP_EXT_AUDIO_PORTS);
        notePorts = extension<clap_plugin_note_ports_t> (CLAP_EXT_NOTE_PORTS);
        stateExt = extension<clap_plugin_state_t> (CLAP_EXT_STATE);
        latencyExt = extension<clap_plugin_latency_t> (CLAP_EXT_LATENCY);
        tailExt = extension<clap_plugin_tail_t> (CLAP_EXT_TAIL);
        gui = extension<clap_plugin_gui_t> (CLAP_EXT_GUI);
        renderExt = extension<clap_plugin_render_t> (CLAP_EXT_RENDER);

        if (notePorts != nullptr)
        {
            if (notePorts->count (plugin, true) > 0)
            {
                clap_note_port_info_t info {};
                if (notePorts->get (plugin, 0, true, &info))
                {
                    noteDialects = info.supported_dialects;
                    clapNotes = (info.supported_dialects & CLAP_NOTE_DIALECT_CLAP) != 0
                             && (info.preferred_dialect == CLAP_NOTE_DIALECT_CLAP || (info.supported_dialects & CLAP_NOTE_DIALECT_MIDI) == 0);
                }
            }

            notesOut = notePorts->count (plugin, false) > 0;
        }

        if (audioPorts != nullptr)
        {
            for (auto input : { true, false })
            {
                auto& ports = input ? inputPorts : outputPorts;
                const auto count = audioPorts->count (plugin, input);

                for (uint32_t i = 0; i < count; ++i)
                {
                    clap_audio_port_info_t info {};
                    ports.push_back (audioPorts->get (plugin, i, input, &info) ? info.channel_count : 0);
                }
            }
        }

        if (params != nullptr)
        {
            const auto count = params->count (plugin);

            for (uint32_t i = 0; i < count; ++i)
            {
                clap_param_info_t info {};

                if (! params->get_info (plugin, i, &info))
                    continue;

                double value = info.default_value;
                params->get_value (plugin, info.id, &value);
                auto parameter = std::make_unique<ClapParameter> (*this, info, value);
                byId[info.id] = parameter.get();
                ordered.push_back (parameter.get());
                addHostedParameter (std::move (parameter));
            }
        }

        description.numInputChannels = getTotalNumInputChannels();
        description.numOutputChannels = getTotalNumOutputChannels();
        hostContext->owner = this;

        // Anything the plugin asked for while it was starting up.
        if (hostContext->callbackRequested || hostContext->restartRequested)
            triggerAsyncUpdate();
    }

    /** JUCE buses for the plugin's audio ports. */
    static BusesProperties busesOf (const clap_plugin_t* plugin)
    {
        BusesProperties buses;

        if (auto* ports = static_cast<const clap_plugin_audio_ports_t*> (plugin->get_extension (plugin, CLAP_EXT_AUDIO_PORTS)))
        {
            for (auto input : { true, false })
            {
                const auto count = ports->count (plugin, input);

                for (uint32_t i = 0; i < count; ++i)
                {
                    clap_audio_port_info_t info {};
                    if (! ports->get (plugin, i, input, &info))
                        info.channel_count = 0;

                    const auto set = info.channel_count == 1 ? juce::AudioChannelSet::mono()
                                   : info.channel_count == 2 ? juce::AudioChannelSet::stereo()
                                                             : juce::AudioChannelSet::discreteChannels ((int) info.channel_count);
                    const auto name = juce::String::fromUTF8 (info.name).isNotEmpty() ? juce::String::fromUTF8 (info.name)
                                                                                      : juce::String (input ? "Input " : "Output ") + juce::String (i + 1);
                    buses.addBus (input, name, set, true);
                }
            }
        }

        return buses;
    }

    ~ClapInstance() override
    {
        hostContext->owner = nullptr;
        cancelPendingUpdate();
        hostContext->stopCallbacks();
        deactivateNow();
        plugin->destroy (plugin);
    }

    //==============================================================================
    const juce::String getName() const override                     { return description.name; }
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
    bool acceptsMidi() const override                               { return noteDialects != 0; }
    bool producesMidi() const override                              { return notesOut; }
    bool isMidiEffect() const override                              { return inputPorts.empty() && outputPorts.empty() && noteDialects != 0; }
    int getNumPrograms() override                                   { return 1; }
    int getCurrentProgram() override                                { return 0; }
    void setCurrentProgram (int) override                           {}
    const juce::String getProgramName (int) override                { return {}; }
    void changeProgramName (int, const juce::String&) override      {}

    double getTailLengthSeconds() const override
    {
        if (tailExt == nullptr || activeRate <= 0)
            return 0.0;

        const auto samples = tailExt->get (plugin);
        return samples == UINT32_MAX ? 0.0 : samples / activeRate;  // "forever": Label keeps processing anyway
    }

    bool isBusesLayoutSupported (const BusesLayout& layout) const override
    {
        // Only the ports the plugin has (CLAP's port configurations aren't offered).
        for (auto input : { true, false })
        {
            const auto& ports = input ? inputPorts : outputPorts;
            const auto& buses = input ? layout.inputBuses : layout.outputBuses;

            if ((size_t) buses.size() != ports.size())
                return false;

            for (size_t i = 0; i < ports.size(); ++i)
                if ((uint32_t) buses.getReference ((int) i).size() != ports[i])
                    return false;
        }

        return true;
    }

    //==============================================================================
    void prepareToPlay (double sampleRate, int blockSize) override
    {
        const juce::ScopedLock lock (getCallbackLock());
        const auto maxFrames = (uint32_t) juce::jmax (32, blockSize);

        if (active && (sampleRate != activeRate || maxFrames > activeMax))
            deactivateNow();

        if (! active)
        {
            activeRate = sampleRate;
            activeMax = maxFrames;

            const auto channels = juce::jmax (1, juce::jmax (sum (inputPorts), sum (outputPorts)));
            scratchIn.setSize (channels, (int) activeMax);
            scratchOut.setSize (channels, (int) activeMax);
            inPointers.assign ((size_t) channels, nullptr);
            outPointers.assign ((size_t) channels, nullptr);
            inBuffers.assign (inputPorts.size(), {});
            outBuffers.assign (outputPorts.size(), {});
            events.reserve (1 << 16, 4096);
            midiOut.ensureSize (8192);

            active = plugin->activate (plugin, activeRate, 1, activeMax);
        }

        setLatencySamples (active && latencyExt != nullptr ? (int) latencyExt->get (plugin) : 0);
    }

    void releaseResources() override
    {
        const juce::ScopedLock lock (getCallbackLock());
        deactivateNow();
    }

    /** Rendering offline (a bounce) or live, passed on with CLAP's render extension, so a plugin
        that renders ahead can finish its audio instead of playing what is ready. The extension is
        main-thread only, and hosts call this from their render thread just before preparing
        (Tracktion does): then it is handed to the message thread and waited for (briefly: the
        message thread doesn't wait for a render), so the plugin knows before the first block. */
    void setNonRealtime (bool offline) noexcept override
    {
        AudioPluginInstance::setNonRealtime (offline);

        if (renderExt == nullptr)
            return;

        if (onMessageThread())
        {
            applyRenderMode();
            return;
        }

        renderModeApplied.reset();     // (a mode applied on the message thread earlier left it signalled)
        renderModeRequested = true;
        triggerAsyncUpdate();
        renderModeApplied.wait (renderModeWaitMs);
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();

        if (! active || n <= 0)
        {
            buffer.clear();
            midi.clear();
            return;
        }

        hostContext->audioThread = std::this_thread::get_id();

        if (! processing)
        {
            processing = plugin->start_processing (plugin);

            if (! processing)
            {
                buffer.clear();
                midi.clear();
                return;
            }
        }

        clap_event_transport_t transport {};
        const auto hasTransport = fillTransport (transport);
        midiOut.clear();

        for (int offset = 0; offset < n; offset += (int) activeMax)
        {
            const auto frames = juce::jmin ((int) activeMax, n - offset);
            events.clear();
            addParameterEvents();
            addMidiEvents (midi, offset, frames);

            // Inputs from a copy (the plugin may write its outputs before it has read its inputs),
            // outputs straight into Label's buffer.
            int ch = 0;
            for (size_t p = 0; p < inputPorts.size(); ++p)
            {
                auto& b = inBuffers[p];
                b = {};
                b.channel_count = inputPorts[p];
                b.data32 = inPointers.data() + ch;

                for (uint32_t c = 0; c < inputPorts[p]; ++c, ++ch)
                {
                    auto* dest = scratchIn.getWritePointer (ch);
                    if (ch < buffer.getNumChannels())
                        juce::FloatVectorOperations::copy (dest, buffer.getReadPointer (ch, offset), frames);
                    else
                        juce::FloatVectorOperations::clear (dest, frames);
                    inPointers[(size_t) ch] = dest;
                }
            }

            ch = 0;
            for (size_t p = 0; p < outputPorts.size(); ++p)
            {
                auto& b = outBuffers[p];
                b = {};
                b.channel_count = outputPorts[p];
                b.data32 = outPointers.data() + ch;

                for (uint32_t c = 0; c < outputPorts[p]; ++c, ++ch)
                    outPointers[(size_t) ch] = ch < buffer.getNumChannels() ? buffer.getWritePointer (ch, offset)
                                                                           : scratchOut.getWritePointer (ch);
            }

            outputOffset = offset;
            clap_output_events_t out { this, pushOutput };

            clap_process_t process {};
            process.steady_time = steadyTime;
            process.frames_count = (uint32_t) frames;
            process.transport = hasTransport ? &transport : nullptr;
            process.audio_inputs = inBuffers.data();
            process.audio_outputs = outBuffers.data();
            process.audio_inputs_count = (uint32_t) inBuffers.size();
            process.audio_outputs_count = (uint32_t) outBuffers.size();
            process.in_events = &events.list;
            process.out_events = &out;

            if (plugin->process (plugin, &process) == CLAP_PROCESS_ERROR)
                for (int c = 0; c < buffer.getNumChannels(); ++c)
                    buffer.clear (c, offset, frames);

            steadyTime += frames;
        }

        // Output channels the plugin doesn't have stay silent.
        for (int c = sum (outputPorts); c < buffer.getNumChannels(); ++c)
            buffer.clear (c, 0, n);

        midi.swapWith (midiOut);
    }

    using juce::AudioPluginInstance::processBlock;

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (stateExt == nullptr)
            return;

        juce::MemoryOutputStream out (data, false);
        clap_ostream_t stream { &out, [] (const clap_ostream_t* s, const void* buffer, uint64_t size) -> int64_t
        {
            return static_cast<juce::MemoryOutputStream*> (s->ctx)->write (buffer, (size_t) size) ? (int64_t) size : -1;
        } };

        stateExt->save (plugin, &stream);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (stateExt == nullptr)
            return;

        juce::MemoryInputStream in (data, (size_t) size, false);
        clap_istream_t stream { &in, [] (const clap_istream_t* s, void* buffer, uint64_t size) -> int64_t
        {
            return static_cast<juce::MemoryInputStream*> (s->ctx)->read (buffer, (int) juce::jmin<uint64_t> (size, 1 << 30));
        } };

        stateExt->load (plugin, &stream);
        refreshParameterValues();
    }

    //==============================================================================
    bool hasEditor() const override
    {
        return gui != nullptr && gui->is_api_supported (plugin, windowApi(), false);
    }

    juce::AudioProcessorEditor* createEditor() override;

    //==============================================================================
    // For the parameters, host callbacks and the editor.
    juce::String valueText (const ClapParameter& p, double plain) const
    {
        char text[256] {};
        if (params != nullptr && params->value_to_text (plugin, p.info.id, plain, text, sizeof (text)))
            return juce::String::fromUTF8 (text);

        return juce::String (plain, 2);
    }

    std::optional<double> textValue (const ClapParameter& p, const juce::String& text) const
    {
        double plain = 0;
        if (params != nullptr && params->text_to_value (plugin, p.info.id, text.toRawUTF8(), &plain))
            return plain;

        return std::nullopt;
    }

    void wake()                         { triggerAsyncUpdate(); }

    /** A parameter changed while the plugin isn't running: tell it on the message thread. */
    void parameterChangedWhileStopped()
    {
        if (! active)
        {
            hostContext->flushRequested = true;
            triggerAsyncUpdate();
        }
    }

    const clap_plugin_t* const plugin;
    const clap_plugin_gui_t* gui = nullptr;
    juce::Component::SafePointer<juce::AudioProcessorEditor> editorShown;

private:
    template <typename T>
    const T* extension (const char* id) const   { return static_cast<const T*> (plugin->get_extension (plugin, id)); }

    static int sum (const std::vector<uint32_t>& ports)
    {
        int total = 0;
        for (auto c : ports)
            total += (int) c;
        return total;
    }

    void deactivateNow()
    {
        if (processing)
        {
            const juce::ScopedValueSetter<bool> audio (inAudioCall, true);
            plugin->stop_processing (plugin);
            processing = false;
        }

        if (active)
        {
            plugin->deactivate (plugin);
            active = false;
        }
    }

    void refreshParameterValues()
    {
        if (params == nullptr)
            return;

        for (auto* p : ordered)
        {
            double value = 0;
            if (params->get_value (plugin, p->info.id, &value))
                p->setFromPlugin (value);
        }
    }

    bool fillTransport (clap_event_transport_t& t) const
    {
        auto* head = getPlayHead();
        const auto pos = head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();

        if (! pos.hasValue())
            return false;

        t.header = header (CLAP_EVENT_TRANSPORT, sizeof (t), 0);

        if (const auto bpm = pos->getBpm())
        {
            t.flags |= CLAP_TRANSPORT_HAS_TEMPO;
            t.tempo = *bpm;
        }

        if (const auto ppq = pos->getPpqPosition())
        {
            t.flags |= CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
            t.song_pos_beats = (clap_beattime) std::llround (*ppq * (double) CLAP_BEATTIME_FACTOR);
            t.bar_start = (clap_beattime) std::llround (pos->getPpqPositionOfLastBarStart().orFallback (0.0) * (double) CLAP_BEATTIME_FACTOR);
            t.bar_number = (int32_t) pos->getBarCount().orFallback (0);
        }

        if (const auto seconds = pos->getTimeInSeconds())
        {
            t.flags |= CLAP_TRANSPORT_HAS_SECONDS_TIMELINE;
            t.song_pos_seconds = (clap_sectime) std::llround (*seconds * (double) CLAP_SECTIME_FACTOR);
        }

        if (const auto sig = pos->getTimeSignature())
        {
            t.flags |= CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
            t.tsig_num = (uint16_t) sig->numerator;
            t.tsig_denom = (uint16_t) sig->denominator;
        }

        if (pos->getIsPlaying())     t.flags |= CLAP_TRANSPORT_IS_PLAYING;
        if (pos->getIsRecording())   t.flags |= CLAP_TRANSPORT_IS_RECORDING;

        if (pos->getIsLooping())
        {
            t.flags |= CLAP_TRANSPORT_IS_LOOP_ACTIVE;
            if (const auto loop = pos->getLoopPoints())
            {
                t.loop_start_beats = (clap_beattime) std::llround (loop->ppqStart * (double) CLAP_BEATTIME_FACTOR);
                t.loop_end_beats = (clap_beattime) std::llround (loop->ppqEnd * (double) CLAP_BEATTIME_FACTOR);
            }
        }

        return true;
    }

    void addParameterEvents() noexcept
    {
        for (auto* p : ordered)
        {
            double plain = 0;

            if (! p->takePending (plain))
                continue;

            clap_event_param_value_t e {};
            e.header = header (CLAP_EVENT_PARAM_VALUE, sizeof (e), 0);
            e.param_id = p->info.id;
            e.cookie = p->info.cookie;
            e.note_id = -1;
            e.port_index = e.channel = e.key = -1;
            e.value = plain;
            events.push (e.header);
        }
    }

    void addMidiEvents (const juce::MidiBuffer& midi, int offset, int frames) noexcept
    {
        if (noteDialects == 0)
            return;

        for (const auto m : midi)
        {
            if (m.samplePosition < offset || m.samplePosition >= offset + frames || m.numBytes <= 0)
                continue;

            const auto time = (uint32_t) (m.samplePosition - offset);
            const auto status = m.data[0] & 0xf0;

            if (clapNotes && m.numBytes >= 3 && (status == 0x90 || status == 0x80))
            {
                clap_event_note_t e {};
                const auto on = status == 0x90 && m.data[2] > 0;
                e.header = header ((uint16_t) (on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), sizeof (e), time);
                e.note_id = -1;
                e.port_index = 0;
                e.channel = (int16_t) (m.data[0] & 0x0f);
                e.key = (int16_t) m.data[1];
                e.velocity = m.data[2] / 127.0;
                events.push (e.header);
            }
            else if ((noteDialects & CLAP_NOTE_DIALECT_MIDI) != 0 && m.data[0] == 0xf0)
            {
                clap_event_midi_sysex_t e {};
                e.header = header (CLAP_EVENT_MIDI_SYSEX, sizeof (e), time);
                e.port_index = 0;
                e.buffer = m.data;
                e.size = (uint32_t) m.numBytes;
                events.push (e.header);
            }
            else if ((noteDialects & CLAP_NOTE_DIALECT_MIDI) != 0 && m.numBytes <= 3)
            {
                clap_event_midi_t e {};
                e.header = header (CLAP_EVENT_MIDI, sizeof (e), time);
                e.port_index = 0;
                std::memcpy (e.data, m.data, (size_t) m.numBytes);
                events.push (e.header);
            }
        }
    }

    static bool CLAP_ABI pushOutput (const clap_output_events_t* list, const clap_event_header_t* e)
    {
        auto& self = *static_cast<ClapInstance*> (list->ctx);

        if (e == nullptr || e->space_id != CLAP_CORE_EVENT_SPACE_ID)
            return true;

        const auto at = self.outputOffset + (int) e->time;

        switch (e->type)
        {
            case CLAP_EVENT_NOTE_ON:
            case CLAP_EVENT_NOTE_OFF:
            {
                const auto& n = *reinterpret_cast<const clap_event_note_t*> (e);
                const auto channel = juce::jlimit (1, 16, n.channel + 1);
                const auto key = juce::jlimit (0, 127, (int) n.key);
                self.midiOut.addEvent (e->type == CLAP_EVENT_NOTE_ON ? juce::MidiMessage::noteOn (channel, key, (float) n.velocity)
                                                                     : juce::MidiMessage::noteOff (channel, key, (float) n.velocity), at);
                break;
            }
            case CLAP_EVENT_MIDI:
            {
                const auto& m = *reinterpret_cast<const clap_event_midi_t*> (e);
                const auto size = juce::MidiMessage::getMessageLengthFromFirstByte (m.data[0]);
                self.midiOut.addEvent (m.data, juce::jlimit (1, 3, size), at);
                break;
            }
            case CLAP_EVENT_MIDI_SYSEX:
            {
                const auto& m = *reinterpret_cast<const clap_event_midi_sysex_t*> (e);
                if (m.buffer != nullptr && m.size > 0)
                    self.midiOut.addEvent (m.buffer, (int) m.size, at);
                break;
            }
            case CLAP_EVENT_PARAM_VALUE:
            {
                const auto& p = *reinterpret_cast<const clap_event_param_value_t*> (e);
                if (const auto found = self.byId.find (p.param_id); found != self.byId.end())
                    found->second->setFromPlugin (p.value);
                break;
            }
            case CLAP_EVENT_PARAM_GESTURE_BEGIN:
            case CLAP_EVENT_PARAM_GESTURE_END:
            {
                const auto& g = *reinterpret_cast<const clap_event_param_gesture_t*> (e);
                if (const auto found = self.byId.find (g.param_id); found != self.byId.end())
                {
                    if (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
                        found->second->beginChangeGesture();
                    else
                        found->second->endChangeGesture();
                }
                break;
            }
            default:
                break;
        }

        return true;
    }

    //==============================================================================
    // Requests from the plugin, handled on the message thread.
    void handleAsyncUpdate() override
    {
        auto& h = *hostContext;

        if (h.restartRequested.exchange (false) && active)
        {
            const juce::ScopedLock lock (getCallbackLock());
            const auto rate = activeRate;
            const auto frames = (int) activeMax;
            deactivateNow();
            prepareToPlay (rate, frames);
            updateHostDisplay (ChangeDetails().withLatencyChanged (true));
        }

        if (h.callbackRequested.exchange (false))
            plugin->on_main_thread (plugin);

        if (renderModeRequested.exchange (false))
            applyRenderMode();

        if (h.flushRequested.exchange (false) && ! active && params != nullptr)
        {
            // Not running: pass Label's changes now, and take the plugin's.
            events.reserve (1 << 16, 4096);
            events.clear();
            addParameterEvents();
            outputOffset = 0;
            clap_output_events_t out { this, pushOutput };
            params->flush (plugin, &events.list, &out);
        }

        if (h.rescanRequested.exchange (false))
        {
            refreshParameterValues();
            updateHostDisplay (ChangeDetails().withParameterInfoChanged (true));
        }

        if (h.dirty.exchange (false))
            updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));

        if (h.resizeRequested.exchange (false) && editorShown != nullptr)
            resizeEditor (h.requestedWidth.load(), h.requestedHeight.load());
    }

    void resizeEditor (uint32_t w, uint32_t h);

    /** Message thread: tells the plugin the mode isNonRealtime() says (if it changed). */
    void applyRenderMode()
    {
        const auto mode = isNonRealtime() ? CLAP_RENDER_OFFLINE : CLAP_RENDER_REALTIME;

        if (mode != renderMode)
        {
            renderMode = mode;
            renderExt->set (plugin, mode);
        }

        renderModeApplied.signal();
    }

    static constexpr int renderModeWaitMs = 2000;

    std::shared_ptr<Module> module;
    std::unique_ptr<HostContext> hostContext;
    juce::PluginDescription description;

    const clap_plugin_params_t* params = nullptr;
    const clap_plugin_audio_ports_t* audioPorts = nullptr;
    const clap_plugin_note_ports_t* notePorts = nullptr;
    const clap_plugin_state_t* stateExt = nullptr;
    const clap_plugin_latency_t* latencyExt = nullptr;
    const clap_plugin_tail_t* tailExt = nullptr;
    const clap_plugin_render_t* renderExt = nullptr;

    clap_plugin_render_mode renderMode = CLAP_RENDER_REALTIME;   // what the plugin was told (message thread)
    std::atomic<bool> renderModeRequested { false };
    juce::WaitableEvent renderModeApplied;

    std::vector<uint32_t> inputPorts, outputPorts;     // channels per port
    uint32_t noteDialects = 0;
    bool clapNotes = false, notesOut = false;

    std::unordered_map<clap_id, ClapParameter*> byId;
    std::vector<ClapParameter*> ordered;

    std::atomic<bool> active { false };     // read by parameters from any thread
    bool processing = false;
    double activeRate = 0;
    uint32_t activeMax = 0;
    std::int64_t steadyTime = 0;
    int outputOffset = 0;

    InputEvents events;
    juce::MidiBuffer midiOut;
    juce::AudioBuffer<float> scratchIn, scratchOut;
    std::vector<float*> inPointers, outPointers;
    std::vector<clap_audio_buffer_t> inBuffers, outBuffers;


    friend struct HostContext;
    friend class ClapParameter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ClapInstance)
};

//==============================================================================
juce::String ClapParameter::getText (float normal, int maximumLength) const
{
    return owner.valueText (*this, toPlain (normal)).substring (0, maximumLength);
}

float ClapParameter::getValueForText (const juce::String& text) const
{
    if (const auto plain = owner.textValue (*this, text))
        return (float) toNormal (*plain);

    return (float) toNormal (text.getDoubleValue());
}

void ClapParameter::requestFlush()
{
    owner.parameterChangedWhileStopped();
}

//==============================================================================
void HostContext::request (std::atomic<bool>& flag)
{
    flag = true;

    if (auto* o = owner.load())
        o->wake();
}

const void* CLAP_ABI HostContext::getExtension (const clap_host_t*, const char* id)
{
    static const clap_host_log_t log { [] (const clap_host_t*, clap_log_severity severity, const char* message)
    {
        if (severity >= CLAP_LOG_WARNING)
            DBG ("CLAP plugin: " << juce::String::fromUTF8 (message != nullptr ? message : ""));
    } };

    static const clap_host_thread_check_t threadCheck {
        [] (const clap_host_t*) { return onMessageThread() && ! inAudioCall; },
        [] (const clap_host_t* h) { return inAudioCall || std::this_thread::get_id() == from (h)->audioThread.load(); } };

    static const clap_host_params_t params {
        [] (const clap_host_t* h, clap_param_rescan_flags) { from (h)->request (from (h)->rescanRequested); },
        [] (const clap_host_t*, clap_id, clap_param_clear_flags) {},
        [] (const clap_host_t* h)
        {
            // Running: its next process call carries the changes. Stopped: flush.
            if (auto* o = from (h)->owner.load())
                o->parameterChangedWhileStopped();
        } };

    static const clap_host_state_t state { [] (const clap_host_t* h) { from (h)->request (from (h)->dirty); } };
    static const clap_host_latency_t latency { [] (const clap_host_t* h) { from (h)->request (from (h)->restartRequested); } };
    static const clap_host_tail_t tail { [] (const clap_host_t*) {} };

    static const clap_host_audio_ports_t audioPorts {
        [] (const clap_host_t*, uint32_t) { return false; },
        [] (const clap_host_t*, uint32_t) {} };

    static const clap_host_note_ports_t notePorts {
        [] (const clap_host_t*) -> uint32_t { return CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI; },
        [] (const clap_host_t*, uint32_t) {} };

    static const clap_host_gui_t gui {
        [] (const clap_host_t*) {},
        [] (const clap_host_t* h, uint32_t width, uint32_t height)
        {
            auto& c = *from (h);
            c.requestedWidth = width;
            c.requestedHeight = height;
            c.request (c.resizeRequested);
            return true;
        },
        [] (const clap_host_t*) { return false; },
        [] (const clap_host_t*) { return false; },
        [] (const clap_host_t*, bool) {} };

    static const clap_host_timer_support_t timerSupport {
        [] (const clap_host_t* h, uint32_t ms, clap_id* id)
        {
            return id != nullptr && onMessageThread() && from (h)->registerTimer (ms, *id);
        },
        [] (const clap_host_t* h, clap_id id)
        {
            return onMessageThread() && from (h)->unregisterTimer (id);
        } };

   #if JUCE_LINUX || JUCE_BSD
    static const clap_host_posix_fd_support_t posixFdSupport {
        [] (const clap_host_t* h, int fd, clap_posix_fd_flags_t flags)
        {
            return onMessageThread() && from (h)->registerFd (fd, flags);
        },
        [] (const clap_host_t* h, int fd, clap_posix_fd_flags_t flags)
        {
            return onMessageThread() && from (h)->modifyFd (fd, flags);
        },
        [] (const clap_host_t* h, int fd)
        {
            return onMessageThread() && from (h)->unregisterFd (fd);
        } };
   #endif

    if (id == nullptr)                                      return nullptr;
    if (std::strcmp (id, CLAP_EXT_LOG) == 0)                return &log;
    if (std::strcmp (id, CLAP_EXT_THREAD_CHECK) == 0)       return &threadCheck;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0)             return &params;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0)              return &state;
    if (std::strcmp (id, CLAP_EXT_LATENCY) == 0)            return &latency;
    if (std::strcmp (id, CLAP_EXT_TAIL) == 0)               return &tail;
    if (std::strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0)        return &audioPorts;
    if (std::strcmp (id, CLAP_EXT_NOTE_PORTS) == 0)         return &notePorts;
    if (std::strcmp (id, CLAP_EXT_GUI) == 0)                return &gui;
    if (std::strcmp (id, CLAP_EXT_TIMER_SUPPORT) == 0)      return &timerSupport;
   #if JUCE_LINUX || JUCE_BSD
    if (std::strcmp (id, CLAP_EXT_POSIX_FD_SUPPORT) == 0)   return &posixFdSupport;
   #endif
    return nullptr;
}

//==============================================================================
/** The plugin's own window, embedded in the editor once the editor is on screen. */
class ClapEditor final : public juce::AudioProcessorEditor,
                         private juce::AsyncUpdater
{
public:
    explicit ClapEditor (ClapInstance& p) : AudioProcessorEditor (p), owner (p)
    {
        created = owner.gui->create (owner.plugin, windowApi(), false);
        uint32_t w = 400, h = 300;

        if (created)
        {
            owner.gui->set_scale (owner.plugin, scale());
            owner.gui->get_size (owner.plugin, &w, &h);
            resizable = owner.gui->can_resize (owner.plugin);
        }

        setResizable (resizable, false);
        setSize ((int) (w / scale()), (int) (h / scale()));
        owner.editorShown = this;
    }

    ~ClapEditor() override
    {
        cancelPendingUpdate();

       #if JUCE_LINUX || JUCE_BSD
        if (embed != nullptr)
            embed->removeClient();   // take the plugin's window out of ours before it goes
       #endif

        if (created)
            owner.gui->destroy (owner.plugin);

       #if JUCE_WINDOWS
        if (auto* hwnd = static_cast<HWND> (host.getHWND()))
        {
            host.setHWND (nullptr);
            DestroyWindow (hwnd);
        }
       #endif

        owner.editorBeingDeleted (this);
    }

    void parentHierarchyChanged() override
    {
       #if JUCE_LINUX || JUCE_BSD
        // On Linux the window around the editor can swap its native window while it opens, and
        // X11 destroys every window inside the old one (the plugin's too): attach once things
        // settle, and again if the native window is replaced later (handleAsyncUpdate).
        triggerAsyncUpdate();
       #else
        auto* peer = getPeer();

        if (! created || attached || peer == nullptr)
            return;

        clap_window_t window {};
        window.api = windowApi();

       #if JUCE_WINDOWS
        // A native window of its own for the plugin to draw in: given JUCE's window itself, the
        // plugin's drawing is painted over by JUCE's (as JUCE's own VST3 hosting avoids too).
        auto* hwnd = CreateWindowExW (0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                      0, 0, juce::jmax (1, (int) (getWidth() * scale())), juce::jmax (1, (int) (getHeight() * scale())),
                                      static_cast<HWND> (peer->getNativeHandle()), nullptr, nullptr, nullptr);
        if (hwnd == nullptr)
            return;

        host.setHWND (hwnd);
        addAndMakeVisible (host);
        host.setBounds (getLocalBounds());
        window.win32 = hwnd;
       #elif JUCE_MAC
        // A native view of its own, for another reason than on Windows: JUCE can replace the window
        // while it opens (making it resizable does), and a plugin's view put straight into the first
        // one went with it (a blank window). JUCE moves this view, and the plugin's in it, along.
        addAndMakeVisible (host);
        host.setBounds (getLocalBounds());
        createHostView (host);
        window.cocoa = host.getView();
       #else
        window.ptr = peer->getNativeHandle();
       #endif

        attached = owner.gui->set_parent (owner.plugin, &window);

        if (attached)
            owner.gui->show (owner.plugin);
       #endif
    }

    void resized() override
    {
       #if JUCE_WINDOWS || JUCE_MAC
        host.setBounds (getLocalBounds());
       #elif JUCE_LINUX || JUCE_BSD
        if (embed != nullptr)
        {
            embed->setBounds (getLocalBounds());
            embed->updateEmbeddedBounds();
        }
       #endif

        if (! attached || ! resizable || settingFromPlugin)
            return;

        auto w = (uint32_t) (getWidth() * scale()), h = (uint32_t) (getHeight() * scale());
        owner.gui->adjust_size (owner.plugin, &w, &h);
        owner.gui->set_size (owner.plugin, w, h);
    }

    void paint (juce::Graphics& g) override     { g.fillAll (juce::Colour (0xff141417)); }

    void handleAsyncUpdate() override
    {
       #if JUCE_LINUX || JUCE_BSD
        auto* peer = getPeer();

        if (peer == nullptr || ! isShowing() || (attached && peer->getNativeHandle() == attachedWindow))
            return;

        // Attached to a native window that has since been replaced: the plugin's window went with
        // it, so make the plugin's GUI again (CLAP has no other way to move it to a new parent).
        if (attached)
        {
            embed.reset();
            owner.gui->destroy (owner.plugin);
            attached = false;
            created = owner.gui->create (owner.plugin, windowApi(), false);
        }

        if (! created)
            return;

        // An X11 window of the plugin's own (XEmbed), as JUCE's VST3 hosting does: given JUCE's
        // top-level window instead, the plugin's drawing is painted over (a blank window).
        embed = std::make_unique<juce::XEmbedComponent> (juce::XEmbedComponentOptions{}.withWantsKeyboardFocus (true)
                                                                                       .withAllowForeignWidgetToResizeComponent (false)
                                                                                       .withIgnoreXembedMapped());
        addAndMakeVisible (*embed);
        embed->setBounds (getLocalBounds());

        clap_window_t window {};
        window.api = windowApi();
        window.x11 = (clap_xwnd) embed->getHostWindowID();

        if (window.x11 == 0)
            return;

        attached = owner.gui->set_parent (owner.plugin, &window);

        if (attached)
        {
            attachedWindow = peer->getNativeHandle();
            owner.gui->show (owner.plugin);
        }
       #endif
    }

    void setFromPlugin (uint32_t w, uint32_t h)
    {
        const juce::ScopedValueSetter<bool> guard (settingFromPlugin, true);
        setSize ((int) (w / scale()), (int) (h / scale()));
        owner.gui->set_size (owner.plugin, w, h);
    }

private:
    double scale() const
    {
       #if JUCE_WINDOWS
        // Windows plugins draw in physical pixels.
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            return d->scale;
       #endif
        return 1.0;
    }

    ClapInstance& owner;
    bool created = false, attached = false, resizable = false, settingFromPlugin = false;
   #if JUCE_WINDOWS
    juce::HWNDComponent host;
   #elif JUCE_MAC
    juce::NSViewComponent host;
   #elif JUCE_LINUX || JUCE_BSD
    std::unique_ptr<juce::XEmbedComponent> embed;
    void* attachedWindow = nullptr;   // the X11 window attached to (a replaced peer can reuse its address)
   #endif
};

juce::AudioProcessorEditor* ClapInstance::createEditor()
{
    return hasEditor() ? new ClapEditor (*this) : nullptr;
}

void ClapInstance::resizeEditor (uint32_t w, uint32_t h)
{
    if (auto* e = dynamic_cast<ClapEditor*> (editorShown.getComponent()))
        e->setFromPlugin (w, h);
}

//==============================================================================
void ClapPluginFormat::findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& results, const juce::String& path)
{
    if (! fileMightContainThisPluginType (path))
        return;

    juce::String error;
    const juce::File file (path);
    const auto module = Module::open (file, error);

    if (module == nullptr)
        return;

    const auto count = module->factory->get_plugin_count (module->factory);

    for (uint32_t i = 0; i < count; ++i)
        if (auto* d = module->factory->get_plugin_descriptor (module->factory, i); d != nullptr && d->id != nullptr && d->name != nullptr)
            results.add (new juce::PluginDescription (describe (*d, file)));
}

bool ClapPluginFormat::fileMightContainThisPluginType (const juce::String& path)
{
    const juce::File f (path);
    return f.hasFileExtension (".clap") && f.exists();
}

juce::String ClapPluginFormat::getNameOfPluginFromIdentifier (const juce::String& path)
{
    return juce::File (path).getFileNameWithoutExtension();
}

bool ClapPluginFormat::pluginNeedsRescanning (const juce::PluginDescription& d)
{
    return juce::File (d.fileOrIdentifier).getLastModificationTime() != d.lastFileModTime;
}

bool ClapPluginFormat::doesPluginStillExist (const juce::PluginDescription& d)
{
    return juce::File (d.fileOrIdentifier).exists();
}

juce::StringArray ClapPluginFormat::searchPathsForPlugins (const juce::FileSearchPath& folders, bool recursive, bool)
{
    juce::StringArray found;

    for (int i = 0; i < folders.getNumPaths(); ++i)
    {
        // .clap is a file on Windows and Linux, a bundle (a folder) on macOS.
        for (const auto& f : folders[i].findChildFiles (juce::File::findFilesAndDirectories, recursive, "*.clap"))
            if (f.hasFileExtension (".clap"))
                found.addIfNotAlreadyThere (f.getFullPathName());
    }

    return found;
}

juce::FileSearchPath ClapPluginFormat::getDefaultLocationsToSearch()
{
    // Where CLAP says plugins live (clap/entry.h), plus CLAP_PATH.
    juce::FileSearchPath paths;

   #if JUCE_WINDOWS
    paths.add (juce::File (juce::SystemStats::getEnvironmentVariable ("COMMONPROGRAMFILES", "C:\\Program Files\\Common Files")).getChildFile ("CLAP"));
    paths.add (juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Programs").getChildFile ("Common").getChildFile ("CLAP"));
    const auto separator = ";";
   #elif JUCE_MAC
    paths.add (juce::File ("/Library/Audio/Plug-Ins/CLAP"));
    paths.add (juce::File ("~/Library/Audio/Plug-Ins/CLAP"));
    const auto separator = ":";
   #else
    paths.add (juce::File ("~/.clap"));
    paths.add (juce::File ("/usr/lib/clap"));
    const auto separator = ":";
   #endif

    for (const auto& p : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("CLAP_PATH", {}), separator, {}))
        if (juce::File::isAbsolutePath (p))
            paths.add (juce::File (p));

    paths.removeNonExistentPaths();
    return paths;
}

void ClapPluginFormat::createPluginInstance (const juce::PluginDescription& d, double sampleRate, int blockSize,
                                             PluginCreationCallback callback)
{
    juce::String error;
    const auto module = Module::open (juce::File (d.fileOrIdentifier), error);

    if (module == nullptr)
        return callback (nullptr, error);

    const auto* desc = findDescriptor (*module, d);

    if (desc == nullptr)
        return callback (nullptr, d.name + " is no longer in " + module->file.getFileName() + ".");

    auto context = std::make_unique<HostContext>();
    const auto* plugin = module->factory->create_plugin (module->factory, &context->host, desc->id);

    if (plugin == nullptr)
        return callback (nullptr, d.name + " couldn't be created.");

    context->plugin = plugin;

    if (! plugin->init (plugin))
    {
        context->stopCallbacks();
        plugin->destroy (plugin);
        return callback (nullptr, d.name + " didn't start.");
    }

    // The buses come from its audio ports, which only an initialised plugin can list.
    auto instance = std::make_unique<ClapInstance> (module, std::move (context), plugin, d, ClapInstance::busesOf (plugin));
    instance->setRateAndBufferSizeDetails (sampleRate, blockSize);
    callback (std::move (instance), {});
}

} // namespace label::clap
