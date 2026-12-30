// LabelPluginHost: runs one third-party plugin for Label, so a plugin that crashes takes down
// only this small program, not Label (docs/design-plugin-isolation.md). Label starts it, talks to
// it through a pipe (requests: load, prepare, state, window) and shared memory (audio, MIDI,
// parameters), and it quits as soon as Label goes away.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "app/FullSpeed.h"
#include "clap/ClapFormat.h"
#include "crash/CrashNote.h"
#include "isolation/PluginWindow.h"
#include "isolation/Protocol.h"
#include <array>
#include "isolation/SharedMemory.h"

#if ! JUCE_WINDOWS
 #include <unistd.h>
#endif

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <crtdbg.h>
#endif

namespace
{
   #if JUCE_WINDOWS && JUCE_DEBUG
    /** The debug runtime's checks (heap corruption, asserts) would open a dialog and freeze
        this helper. Write a report and end it instead: to Label that's a crash like any other. */
    int reportAndExit (int type, char* message, int*)
    {
        if (type == _CRT_WARN)
            return FALSE;

        label::crashnote::write (message != nullptr ? message : "the debug runtime's checks");
        TerminateProcess (GetCurrentProcess(), 3);
        return TRUE;
    }
   #endif
}

namespace label::isolation
{

namespace
{
    constexpr int mask = ringSamples - 1;

    /** The transport as Label saw it at the start of the block being processed. */
    class SharedPlayHead final : public juce::AudioPlayHead
    {
    public:
        Block block;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (block.playing != 0);
            info.setIsRecording (block.recording != 0);
            info.setIsLooping (block.looping != 0);
            info.setBpm (block.bpm);
            info.setPpqPosition (block.ppqPosition);
            info.setPpqPositionOfLastBarStart (block.ppqBarStart);
            info.setTimeInSamples (block.timeInSamples);
            info.setTimeSignature (TimeSignature { block.numerator, block.denominator });
            info.setLoopPoints (LoopPoints { block.loopStartPpq, block.loopEndPpq });
            return info;
        }
    };

    class EditorWindow final : public PluginWindow
    {
    public:
        using PluginWindow::PluginWindow;
        void closeButtonPressed() override  { putAway(); }
    };
}

class Host final : public juce::ChildProcessWorker,
                   private juce::AudioProcessorListener,
                   private juce::Thread
{
public:
    Host() : juce::Thread ("Label plugin audio") {}

    ~Host() override
    {
        stopAudio();
        window.reset();

        if (plugin != nullptr)
            plugin->removeListener (this);

        plugin.reset();
    }

    void handleConnectionLost() override
    {
        // Label quit, crashed or gave up on us: nobody needs this plugin any more.
        juce::MessageManager::callAsync ([] { juce::JUCEApplicationBase::quit(); });

        // A plugin hung on the message thread (Label gives up on a scan that hangs) would keep
        // that quit from ever running, and this process alive for good: end it regardless.
        juce::Thread::launch ([]
        {
            juce::Thread::sleep (3000);
            juce::Process::terminate();
        });
    }

    void handleMessageFromCoordinator (const juce::MemoryBlock& data) override
    {
        // Plugins expect their calls on the message thread.
        juce::MessageManager::callAsync ([this, message = decode (data)] { handle (message); });
    }

private:
    void reply (const juce::ValueTree& request, juce::ValueTree answer)
    {
        if ((int) request[ids::id] == 0)
            return;

        answer.setProperty (ids::id, request[ids::id], nullptr);
        sendMessageToCoordinator (encode (answer));
    }

    void replyError (const juce::ValueTree& request, const juce::String& message)
    {
        juce::ValueTree answer (ids::reply);
        answer.setProperty (ids::error, message, nullptr);
        reply (request, answer);
    }

    void handle (const juce::ValueTree& request)
    {
        const auto type = request[ids::type].toString();
        juce::ValueTree answer (ids::reply);

        if (type == ids::hello.toString())
        {
           #if JUCE_WINDOWS
            answer.setProperty (ids::pid, (int) GetCurrentProcessId(), nullptr);
           #else
            answer.setProperty (ids::pid, (int) getpid(), nullptr);
           #endif
            return reply (request, answer);
        }

        if (type == ids::load.toString())
            return load (request);

        if (type == ids::scan.toString())
            return scan (request);

        if (plugin == nullptr)
            return replyError (request, "No plugin is loaded.");

        if (type == ids::prepare.toString())
        {
            stopAudio();
            const auto rate = (double) request[ids::sampleRate];
            sampleRate = rate;
            blockSize = juce::jmax (1, (int) request[ids::blockSize]);
            // Plugins expect a release before they're prepared again: without one, a plugin
            // can keep buffers sized for the old block and write past their end when the new
            // block is longer (Label prepares live playback and exports at different sizes).
            if (prepared)
                plugin->releaseResources();

            plugin->setRateAndBufferSizeDetails (rate, blockSize);
            plugin->prepareToPlay (rate, blockSize);
            prepared = true;
            buffer.setSize (juce::jmax (1, juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels())), blockSize);
            midi.ensureSize (2048);
            done = shared->blocksWritten.load(); // older blocks were for the plugin as it was
            shared->blocksDone.store (done);
            shared->latencySamples.store (plugin->getLatencySamples());
            startThread (juce::Thread::Priority::highest);
            answer.setProperty (ids::latency, plugin->getLatencySamples(), nullptr);
        }
        else if (type == ids::release.toString())
        {
            stopAudio();

            if (prepared)
                plugin->releaseResources();

            prepared = false;
        }
        else if (type == ids::getState.toString())
        {
            juce::MemoryBlock state;
            plugin->getStateInformation (state);
            answer.setProperty (ids::state, state, nullptr);
        }
        else if (type == ids::setState.toString())
        {
            if (const auto* state = request[ids::state].getBinaryData())
                plugin->setStateInformation (state->getData(), (int) state->getSize());

            // Its parameters moved: Label should see where they are now.
            reportAllParameters();
        }
        else if (type == ids::parameterText.toString() || type == ids::parameterValue.toString())
        {
            const auto& params = plugin->getParameters();
            const auto index = (int) request[ids::index];

            if (! juce::isPositiveAndBelow (index, params.size()))
                return replyError (request, "No such parameter.");

            if (type == ids::parameterText.toString())
                answer.setProperty (ids::text, params[index]->getText ((float) request[ids::value], 1024), nullptr);
            else
                answer.setProperty (ids::value, params[index]->getValueForText (request[ids::text].toString()), nullptr);
        }
        else if (type == ids::showEditor.toString())
        {
            if (window == nullptr)
            {
                auto* editor = plugin->hasEditor() ? plugin->createEditorIfNeeded() : nullptr;

                if (editor == nullptr)
                    return replyError (request, plugin->getName() + " has no window of its own.");

                window = std::make_unique<EditorWindow> (plugin->getName(), editor, (std::int64_t) (juce::int64) request[ids::mainWindow]);
                window->onKey = [this] (const juce::KeyPress& key) { sendKey (key); };
            }

            window->bringUp();
        }
        else if (type == ids::setOffline.toString())
        {
            // Here, on the helper's message thread: CLAP's render extension must be told on the
            // plugin's main thread. VST3 plugins hear it with their next block.
            plugin->setNonRealtime ((bool) request[ids::offline]);
        }
        else if (type == ids::crashForTesting.toString())
        {
            // As a buggy plugin would.
            volatile int* nowhere = nullptr;
            *nowhere = 1;
        }
        else if (type == ids::keyForTesting.toString())
        {
            sendKey (juce::KeyPress ((int) request[ids::code], juce::ModifierKeys ((int) request[ids::modifiers]), 0));
        }
        else if (type == ids::editForTesting.toString())
        {
            // As the plugin's own window would.
            if (auto* param = plugin->getParameters()[(int) request[ids::index]])
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost ((float) request[ids::value]);
                param->endChangeGesture();
            }
            else
                plugin->updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
        }

        reply (request, answer);
    }

    /** A key the plugin left alone, pressed in its window: Label's to act on. (Message thread, as
        every reply: the pipe takes one message at a time.) */
    void sendKey (const juce::KeyPress& pressed)
    {
        juce::ValueTree message (ids::key);
        message.setProperty (ids::code, pressed.getKeyCode(), nullptr);
        message.setProperty (ids::modifiers, pressed.getModifiers().getRawFlags(), nullptr);
        message.setProperty (ids::character, (int) pressed.getTextCharacter(), nullptr);
        sendMessageToCoordinator (encode (message));
    }

    void addFormats()
    {
        juce::addDefaultFormatsToManager (formats);
        formats.addFormat (std::make_unique<label::clap::ClapPluginFormat>());
    }

    /** Lists the plugins in one file. Loading a plugin's code to ask it can crash or hang: that
        happens here, where it only ends this helper (Label then skips the file). */
    void scan (const juce::ValueTree& request)
    {
        if (formats.getNumFormats() == 0)
            addFormats();

        juce::ValueTree answer (ids::reply);

        for (auto* format : formats.getFormats())
        {
            if (format->getName() != request[ids::format].toString())
                continue;

            juce::OwnedArray<juce::PluginDescription> found;
            format->findAllTypesForFile (found, request[ids::file].toString());

            for (auto* d : found)
            {
                juce::ValueTree item (ids::found);
                item.setProperty (ids::description, d->createXml()->toString(), nullptr);
                answer.appendChild (item, nullptr);
            }
        }

        reply (request, answer);
    }

    void load (const juce::ValueTree& request)
    {
        juce::PluginDescription description;

        if (auto xml = juce::parseXML (request[ids::description].toString()); xml == nullptr || ! description.loadFromXml (*xml))
            return replyError (request, "The plugin description didn't arrive.");

        memory = SharedMemory::open (request[ids::memory].toString(), sharedBytes);
        wake = CrossProcessEvent::open (request[ids::wake].toString());

        if (memory == nullptr || wake == nullptr)
            return replyError (request, "Couldn't open the memory Label shares with the plugin.");

        shared = static_cast<Shared*> (memory->data());

        if (shared->magicNumber != magic || shared->versionNumber != version)
            return replyError (request, "This plugin helper doesn't match this version of Label.");

        if (formats.getNumFormats() == 0)
            addFormats();

        juce::String error;
        plugin = formats.createPluginInstance (description, (double) request[ids::sampleRate], (int) request[ids::blockSize], error);

        if (plugin == nullptr)
            return replyError (request, error.isNotEmpty() ? error : description.name + " couldn't be loaded.");

        plugin->enableAllBuses();
        plugin->setNonRealtime ((bool) request[ids::offline]);
        plugin->setPlayHead (&playHead);
        plugin->addListener (this);
        sendsMidi = plugin->producesMidi();
        isInstrument = plugin->getPluginDescription().isInstrument;

        const auto& params = plugin->getParameters();
        shared->numParameters = juce::jmin (params.size(), maxParameters);

        juce::ValueTree answer (ids::reply);
        answer.setProperty (ids::name, plugin->getName(), nullptr);
        answer.setProperty (ids::inputs, juce::jmin (maxChannels, plugin->getMainBusNumInputChannels()), nullptr);
        answer.setProperty (ids::outputs, juce::jmin (maxChannels, plugin->getMainBusNumOutputChannels()), nullptr);
        answer.setProperty (ids::acceptsMidi, plugin->acceptsMidi(), nullptr);
        answer.setProperty (ids::producesMidi, plugin->producesMidi(), nullptr);
        answer.setProperty (ids::hasEditor, plugin->hasEditor(), nullptr);
        answer.setProperty (ids::tailSeconds, plugin->getTailLengthSeconds(), nullptr);
        answer.setProperty (ids::latency, plugin->getLatencySamples(), nullptr);

        for (int i = 0; i < shared->numParameters; ++i)
        {
            auto* p = params[i];
            const auto value = p->getValue();
            shared->parameters[i].host.store (value);
            shared->parameters[i].plugin.store (value);

            juce::ValueTree info (ids::parameter);
            auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (p);
            info.setProperty (ids::paramId, hosted != nullptr ? hosted->getParameterID() : juce::String (i), nullptr);
            info.setProperty (ids::name, p->getName (256), nullptr);
            info.setProperty (ids::label, p->getLabel(), nullptr);
            info.setProperty (ids::defaultValue, p->getDefaultValue(), nullptr);
            info.setProperty (ids::steps, p->getNumSteps(), nullptr);
            info.setProperty (ids::discrete, p->isDiscrete(), nullptr);
            info.setProperty (ids::boolean, p->isBoolean(), nullptr);
            info.setProperty (ids::automatable, p->isAutomatable(), nullptr);
            info.setProperty (ids::value, value, nullptr);
            answer.appendChild (info, nullptr);
        }

        reply (request, answer);
    }

    void reportAllParameters()
    {
        const auto& params = plugin->getParameters();

        for (int i = 0; i < shared->numParameters; ++i)
            report (i, params[i]->getValue());
    }

    void report (int index, float value)
    {
        auto& p = shared->parameters[index];
        p.host.store (value);
        p.plugin.store (value);
        p.changes.fetch_add (1);
        shared->pluginChanges.fetch_add (1, std::memory_order_release);
    }

    //==============================================================================
    // The plugin's own changes (its window, its presets).
    void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value) override
    {
        if (juce::isPositiveAndBelow (index, shared->numParameters))
            report (index, value);
    }

    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override
    {
        if (juce::isPositiveAndBelow (index, shared->numParameters))
        {
            gestures[(size_t) index].begin();
            shared->parameters[index].gesturesBegun.fetch_add (1);
            shared->pluginChanges.fetch_add (1, std::memory_order_release);
        }
    }

    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int index) override
    {
        if (juce::isPositiveAndBelow (index, shared->numParameters) && gestures[(size_t) index].end())
        {
            shared->parameters[index].gesturesEnded.fetch_add (1);
            shared->pluginChanges.fetch_add (1, std::memory_order_release);
        }
    }

    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (details.latencyChanged)
            shared->latencySamples.store (plugin->getLatencySamples());

        if (details.parameterInfoChanged || details.programChanged)
            shared->displayChanges.fetch_add (1);

        // A sample loaded, notes drawn: no parameter moved, but there is something new to save.
        if (details.nonParameterStateChanged)
            shared->settingsChanges.fetch_add (1);
    }

    //==============================================================================
    // The audio thread: waits for Label's blocks and processes them in order.
    void run() override
    {
        juce::ScopedNoDenormals noDenormals;

        while (! threadShouldExit())
        {
            wake->wait (20);
            processWaitingBlocks();
        }
    }

    void stopAudio()
    {
        signalThreadShouldExit();
        if (wake != nullptr)
            wake->signal();
        stopThread (2000);
    }

    void processWaitingBlocks()
    {
        const auto written = shared->blocksWritten.load (std::memory_order_acquire);

        // Hopelessly behind (the plugin stalled): skip to the recent blocks.
        if (written - done > blockRing)
            done = written - blockRing / 2;

        // The main buses, which come first in the plugin's buffer. A sidechain input gets silence.
        const auto numIn = juce::jmin (maxChannels, plugin->getMainBusNumInputChannels());
        const auto numOut = juce::jmin (maxChannels, plugin->getMainBusNumOutputChannels());

        while (done < written && ! threadShouldExit())
        {
            playHead.block = shared->blocks[done % blockRing];
            const auto& b = playHead.block;

            // The parameter changes Label made before this block (automation, the mixer), applied
            // now: the plugin moves in step with the audio (Tracktion splits an automated block
            // into short pieces, each with its values).
            // From where it left off, so the changes of blocks it skipped (after a prepare, or
            // when far behind) still arrive. Too far behind to have them all, it takes Label's
            // latest value of every parameter instead.
            {
                const auto& params = plugin->getParameters();

                if (b.paramEnd - paramsApplied > (std::int64_t) paramRing)
                {
                    for (int i = 0; i < shared->numParameters; ++i)
                        params[i]->setValue (shared->parameters[i].host.load (std::memory_order_relaxed));

                    paramsApplied = b.paramEnd;
                }

                for (; paramsApplied < b.paramEnd; ++paramsApplied)
                {
                    const auto& change = shared->paramChanges[paramsApplied % paramRing];

                    if (juce::isPositiveAndBelow (change.index, shared->numParameters))
                        params[change.index]->setValue (change.value);
                }
            }

            // Blocks skipped (after a prepare, or when far behind) play as silence, not as
            // whatever an earlier pass left in the ring.
            if (b.start > lastEnd)
                for (auto at = juce::jmax (lastEnd, b.start - (std::int64_t) ringSamples); at < b.start; ++at)
                    for (int ch = 0; ch < numOut; ++ch)
                        shared->out[ch][at & mask] = 0.0f;

            lastEnd = b.start + b.length;
            const auto began = juce::Time::getHighResolutionTicks();

            // In pieces no longer than the plugin was prepared for.
            for (int offset = 0; offset < b.length; offset += blockSize)
            {
                const auto n = juce::jmin (blockSize, (int) b.length - offset);
                const auto start = b.start + offset;
                buffer.setSize (buffer.getNumChannels(), n, false, false, true);
                buffer.clear();

                for (int ch = 0; ch < juce::jmin (numIn, buffer.getNumChannels()); ++ch)
                {
                    auto* dest = buffer.getWritePointer (ch);
                    for (int i = 0; i < n; ++i)
                        dest[i] = shared->in[ch][(start + i) & mask];
                }

                midi.clear();
                for (auto m = b.midiBegin; m < b.midiEnd; ++m)
                {
                    const auto& e = shared->midi[m % midiRing];
                    if (e.time >= start && e.time < start + n && e.size > 0)
                        midi.addEvent (e.data, e.size, (int) (e.time - start));
                }

                {
                    const juce::ScopedLock lock (plugin->getCallbackLock());

                    if (plugin->isSuspended())
                        buffer.clear();
                    else
                        plugin->processBlock (buffer, midi);
                }

                if (isInstrument)
                    mixFurtherOutputs (n);

                for (int ch = 0; ch < numOut; ++ch)
                {
                    const auto* src = ch < buffer.getNumChannels() ? buffer.getReadPointer (ch) : nullptr;
                    for (int i = 0; i < n; ++i)
                        shared->out[ch][(start + i) & mask] = src != nullptr ? src[i] : 0.0f;
                }

                // What it sent out, published before `processed` so Label sees it with the audio.
                if (sendsMidi)
                {
                    auto written = shared->midiOutWritten.load (std::memory_order_relaxed);

                    for (const auto m : midi)
                    {
                        if (m.numBytes <= 0 || m.numBytes > (int) sizeof (MidiEvent::data))
                            continue;

                        auto& e = shared->midiOut[written % midiRing];
                        e.time = start + juce::jlimit (0, n - 1, m.samplePosition);
                        e.size = m.numBytes;
                        std::memcpy (e.data, m.data, (size_t) m.numBytes);
                        ++written;
                    }

                    shared->midiOutWritten.store (written, std::memory_order_release);
                }

                shared->processed.store (start + n, std::memory_order_release);
            }

            // Its share of the time the block lasts: Label never waits for it, so only it can tell.
            if (b.length > 0 && sampleRate > 0)
            {
                const auto took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - began);
                const auto before = shared->load.load (std::memory_order_relaxed);
                shared->load.store (before + 0.2f * ((float) (took * sampleRate / b.length) - before), std::memory_order_relaxed);
            }

            ++done;
            shared->blocksDone.store (done, std::memory_order_release);
        }
    }

    /** Adds an instrument's further outputs (a drum plugin's snare on its own output) to its main one:
        its track has only that, and they'd be silent. patches/tracktion_engine/0018 does the same for
        a plugin inside Label. */
    void mixFurtherOutputs (int numSamples)
    {
        const auto main = plugin->getMainBusNumOutputChannels();

        for (int b = 1; main > 0 && b < plugin->getBusCount (false); ++b)
        {
            const auto channels = plugin->getChannelCountOfBus (false, b);

            for (int ch = 0; ch < (channels == 1 ? main : channels); ++ch)   // a mono one on every side
                if (const auto from = plugin->getChannelIndexInProcessBlockBuffer (false, b, channels == 1 ? 0 : ch);
                    from < buffer.getNumChannels())
                    buffer.addFrom (ch % main, 0, buffer, from, 0, numSamples);
        }
    }

    juce::AudioPluginFormatManager formats;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::unique_ptr<SharedMemory> memory;
    std::unique_ptr<CrossProcessEvent> wake;
    Shared* shared = nullptr;
    std::unique_ptr<EditorWindow> window;
    SharedPlayHead playHead;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    int blockSize = 512;
    double sampleRate = 0;
    std::int64_t done = 0, lastEnd = 0;
    std::int64_t paramsApplied = 0;   // parameter changes taken from the ring so far (Label's count)
    std::array<GestureGate, maxParameters> gestures;  // gestures open per parameter (stray ends dropped)
    bool prepared = false, sendsMidi = false, isInstrument = false;
};

} // namespace label::isolation

//==============================================================================
class LabelPluginHostApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return "LabelPluginHost"; }
    const juce::String getApplicationVersion() override    { return "1"; }
    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String& commandLine) override
    {
        label::fullspeed::ask();

       #if JUCE_WINDOWS
        // A crashing plugin ends this process quietly: Label tells the user, not Windows.
        SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        #if JUCE_DEBUG
         _CrtSetReportHook (reportAndExit);
        #endif
       #endif

        // A crash leaves a note for whoever investigates (the plugin's maker, or us), beside Label's own.
        label::crashnote::install (label::crashnote::folder ("Label"), "LabelPluginHost", "plugin-helper-");

        host = std::make_unique<label::isolation::Host>();

        if (! host->initialiseFromCommandLine (commandLine, label::isolation::commandLineId, label::isolation::silenceTimeoutMs))
        {
            host.reset();
            quit(); // started by hand, not by Label
        }
    }

    void shutdown() override                                { host.reset(); }
    void systemRequestedQuit() override                     { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

private:
    std::unique_ptr<label::isolation::Host> host;
};

START_JUCE_APPLICATION (LabelPluginHostApplication)
