// LabelVoiceHost: runs DiffSinger voices for Label, so a model that crashes or hangs ends this
// small program and not Label (docs/plan-m6.md, step 2). Label starts it when a DiffSinger track
// first needs it, talks to it through a pipe (voicehost/Protocol.h), and it ends as soon as Label
// goes away. No window: a console program Label starts hidden.
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include "vocal/diffsinger/Voice.h"
#include "voicehost/Onnx.h"
#include "voicehost/Singer.h"
#include "voicehost/Protocol.h"

#include <map>
#include <mutex>
#include <thread>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <crtdbg.h>
#else
 #include <unistd.h>
#endif

namespace
{
    /** Where the helper writes why it died: next to Label's own crash reports, or in the folder
        LABEL_CRASH_FOLDER names (the unit tests crash helpers on purpose: not into the user's). */
    void writeReport (const juce::String& what)
    {
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        base = base.getChildFile ("Application Support"); // ~/Library on macOS (AppFolders.h)
       #endif
        auto folder = base.getChildFile ("Label").getChildFile ("Crashes");

        if (const auto own = juce::SystemStats::getEnvironmentVariable ("LABEL_CRASH_FOLDER", {}); juce::File::isAbsolutePath (own))
            folder = juce::File (own);

        auto file = folder.getChildFile ("voice-helper-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".txt");
        file.getParentDirectory().createDirectory();
        file.replaceWithText (what + "\n\n" + juce::SystemStats::getStackBacktrace());
    }

   #if JUCE_WINDOWS && JUCE_DEBUG
    /** The debug runtime's checks would open a dialog and freeze the helper: report and end instead. */
    int reportAndExit (int type, char* message, int*)
    {
        if (type == _CRT_WARN)
            return FALSE;

        writeReport ("Debug runtime: " + juce::String (message != nullptr ? message : ""));
        TerminateProcess (GetCurrentProcess(), 3);
        return TRUE;
    }
   #endif

    int processId()
    {
       #if JUCE_WINDOWS
        return (int) GetCurrentProcessId();
       #else
        return (int) getpid();
       #endif
    }
}

namespace label::voicehost
{

class Host final : public juce::ChildProcessWorker
{
public:
    juce::WaitableEvent finished;

    ~Host() override
    {
        jobs.removeAllJobs (true, 2000);
    }

    void handleConnectionLost() override
    {
        // Label quit, crashed or gave up on us (a stuck request): nobody needs these voices now.
        finished.signal();

        // A model stuck on the job thread would keep main() from ever returning: end regardless.
        juce::Thread::launch ([]
        {
            juce::Thread::sleep (3000);
            juce::Process::terminate();
        });
    }

    void handleMessageFromCoordinator (const juce::MemoryBlock& data) override
    {
        const auto message = decode (data);
        const auto type = message[ids::type].toString();

        // Quick requests are answered on the pipe's thread; work goes to the job thread, so a
        // long or stuck model never keeps the pipe from answering.
        if (type == ids::hello.toString() || type == ids::echo.toString())
            return handle (message);

        jobs.addJob ([this, message] { handle (message); });
    }

private:
    void handle (const juce::ValueTree& request)
    {
        const auto type = request[ids::type].toString();
        juce::ValueTree answer (ids::reply);

        try
        {
            if (type == ids::hello.toString())
            {
                answer.setProperty (ids::version, version, nullptr);
                answer.setProperty (ids::pid, processId(), nullptr);
            }
            else if (type == ids::echo.toString())
            {
                answer.setProperty (ids::data, request[ids::data], nullptr);
            }
            else if (type == ids::load.toString())
            {
                const juce::File folder (request[ids::voice].toString());
                const auto language = request[ids::language].toString();
                auto voice = std::make_shared<const vocal::diffsinger::Voice> (vocal::diffsinger::loadVoice (folder, language.toStdString()));
                answer.setProperty (ids::name, juce::String::fromUTF8 (voice->name.c_str()), nullptr);

                const std::scoped_lock sl (voicesLock);
                voices[keyOf (folder, language)] = std::move (voice);
            }
            else if (type == ids::unload.toString())
            {
                const std::scoped_lock sl (voicesLock);
                voices.erase (keyOf (juce::File (request[ids::voice].toString()), request[ids::language].toString()));
            }
            else if (type == ids::loaded.toString())
            {
                const std::scoped_lock sl (voicesLock);

                for (const auto& [key, voice] : voices)
                {
                    juce::ValueTree v (ids::voice);
                    v.setProperty (ids::voice, key, nullptr);
                    v.setProperty (ids::name, juce::String::fromUTF8 (voice->name.c_str()), nullptr);
                    answer.appendChild (v, nullptr);
                }
            }
            else if (type == ids::sing.toString())
            {
                singInto (request, answer);
            }
            else if (type == ids::run.toString())
            {
                std::vector<onnx::Tensor> inputs;

                for (const auto& child : request)
                    if (child.hasType (ids::tensor))
                        inputs.push_back (toTensor (child));

                for (const auto& t : ort().run (juce::File (request[ids::model].toString()), inputs))
                    answer.appendChild (fromTensor (t), nullptr);
            }
            else if (type == ids::forget.toString())
            {
                if (runtime != nullptr)
                    runtime->forget (juce::File (request[ids::model].toString()));
            }
            else if (type == ids::onnx.toString())
            {
                auto& r = ort();
                answer.setProperty (ids::ortVersion, juce::String (r.version()), nullptr);
                answer.setProperty (ids::telemetryVariable, juce::SystemStats::getEnvironmentVariable ("ORT_DISABLE_TELEMETRY", {}), nullptr);
                answer.setProperty (ids::telemetryEventsOff, r.telemetryEventsDisabled(), nullptr);
            }
            else if (type == ids::crashForTesting.toString())
            {
                // As a broken model would.
                volatile int* nowhere = nullptr;
                *nowhere = 1;
            }
            else if (type == ids::hangForTesting.toString())
            {
                // As a stuck model would: never answers. Label ends the helper when it gives up.
                for (;;)
                    juce::Thread::sleep (1000);
            }
            else
            {
                answer.setProperty (ids::error, "The voice helper doesn't know \"" + type + "\" (an older helper?).", nullptr);
            }
        }
        catch (const std::exception& e)
        {
            answer.setProperty (ids::error, juce::String::fromUTF8 (e.what()), nullptr);
        }

        answer.setProperty (ids::id, request[ids::id], nullptr);
        const auto data = encode (answer);

        // One reply at a time: quick ones go from the pipe's thread, work from the job thread, and
        // JUCE lets both write at once (on macOS their bytes interleave; VoiceHost.cpp's ask).
        const std::scoped_lock sl (sendLock);
        sendMessageToCoordinator (data);
    }

    static juce::String keyOf (const juce::File& folder, const juce::String& language)
    {
        return folder.getFullPathName() + "|" + language;
    }

    /** ONNX Runtime, started on the first request that runs a model (job thread only). */
    onnx::Runtime& ort()
    {
        if (runtime == nullptr)
            runtime = std::make_unique<onnx::Runtime>();

        return *runtime;
    }

    static onnx::Tensor toTensor (const juce::ValueTree& t)
    {
        onnx::Tensor out;
        out.name = t[ids::name].toString().toStdString();
        const auto dtype = t[ids::dtype].toString();
        out.type = dtype == "int64" ? onnx::Tensor::Type::int64
                 : dtype == "bool"  ? onnx::Tensor::Type::boolean
                                    : onnx::Tensor::Type::float32;

        for (const auto& d : juce::StringArray::fromTokens (t[ids::shape].toString(), ",", ""))
            out.shape.push_back (d.trim().getLargeIntValue());

        if (const auto* data = t[ids::data].getBinaryData())
            out.data = *data;

        return out;
    }

    static juce::ValueTree fromTensor (const onnx::Tensor& t)
    {
        juce::ValueTree out (ids::tensor);
        out.setProperty (ids::name, juce::String (t.name), nullptr);
        out.setProperty (ids::dtype, t.type == onnx::Tensor::Type::int64 ? "int64" : t.type == onnx::Tensor::Type::boolean ? "bool" : "float", nullptr);

        juce::StringArray dims;
        for (auto d : t.shape)
            dims.add (juce::String (d));

        out.setProperty (ids::shape, dims.joinIntoString (","), nullptr);
        out.setProperty (ids::data, t.data, nullptr);
        return out;
    }

    std::unique_ptr<onnx::Runtime> runtime;

    /** The singer for a voice, language and vocoders folder: loaded once, kept (job thread only). */
    Singer& singerFor (const juce::File& folder, const juce::String& language, const juce::File& vocoders)
    {
        const auto key = keyOf (folder, language) + "|" + vocoders.getFullPathName();

        if (auto it = singers.find (key); it != singers.end())
            return *it->second;

        auto voice = std::make_shared<const vocal::diffsinger::Voice> (vocal::diffsinger::loadVoice (folder, language.toStdString()));
        auto vocoder = vocal::diffsinger::findVocoder (*voice, vocoders);
        auto singer = std::make_unique<Singer> (voice, std::move (vocoder), ort());
        auto& s = *singer;
        singers[key] = std::move (singer);
        return s;
    }

    void singInto (const juce::ValueTree& request, juce::ValueTree& answer)
    {
        vocal::Phrase notes;
        vocal::Expression expression;

        for (const auto& child : request)
        {
            if (child.hasType (ids::note))
            {
                vocal::VocalNote n;
                n.start = child[ids::start];
                n.end = child[ids::end];
                n.pitch = child[ids::pitch];
                n.lyric = child[ids::lyric].toString();
                // The user's sound edits (Vocal Editor), as Label stores them on notes.
                if (const auto sounds = child[ids::sounds].toString(); sounds.isNotEmpty())
                {
                    auto* o = new juce::DynamicObject();
                    o->setProperty ("sounds", juce::JSON::parse (sounds));
                    o->setProperty ("soundsFor", n.lyric);
                    n.sounds = vocal::readSoundEdits (juce::var (o)).sounds;
                }
                notes.push_back (n);
            }
            else if (child.hasType (ids::curve))
            {
                const auto name = child[ids::param].toString();
                const auto* data = child[ids::data].getBinaryData();
                const vocal::Param params[] { vocal::Param::pitch, vocal::Param::volume, vocal::Param::gender, vocal::Param::tension, vocal::Param::breath };
                const char* names[] { "pitch", "volume", "gender", "tension", "breath" };

                for (int i = 0; i < 5; ++i)
                {
                    if (name != names[i] || data == nullptr)
                        continue;

                    const auto* values = static_cast<const double*> (data->getData());
                    for (size_t j = 0; j + 1 < data->getSize() / sizeof (double); j += 2)
                        expression[params[i]].points.push_back ({ values[j], (float) values[j + 1] });
                }
            }
        }

        Quality quality;
        quality.acousticSteps = request.getProperty (ids::acousticSteps, quality.acousticSteps);
        quality.pitchSteps = request.getProperty (ids::pitchSteps, quality.pitchSteps);
        quality.depth = (float) (double) request.getProperty (ids::depth, -1.0);
        expression.strength = (float) (double) request.getProperty (ids::strength, 1.0);

        auto& singer = singerFor (juce::File (request[ids::voice].toString()), request[ids::language].toString(),
                                  juce::File (request[ids::vocoders].toString()));
        const auto sung = singer.sing (notes, expression, quality, request[ids::speaker].toString().toStdString());

        answer.setProperty (ids::audio, juce::MemoryBlock (sung.audio.data(), sung.audio.size() * sizeof (float)), nullptr);
        answer.setProperty (ids::sampleRate, sung.sampleRate, nullptr);
        answer.setProperty (ids::start, sung.start, nullptr);
        answer.setProperty (ids::frameSeconds, sung.frameSeconds, nullptr);
        answer.setProperty (ids::pitch, juce::MemoryBlock (sung.pitch.data(), sung.pitch.size() * sizeof (float)), nullptr);
        answer.setProperty (ids::basePitch, juce::MemoryBlock (sung.basePitch.data(), sung.basePitch.size() * sizeof (float)), nullptr);
        answer.setProperty (ids::secondsDuration, sung.seconds.phonemes + sung.seconds.duration, nullptr);
        answer.setProperty (ids::secondsPitch, sung.seconds.pitch, nullptr);
        answer.setProperty (ids::secondsAcoustic, sung.seconds.acoustic, nullptr);
        answer.setProperty (ids::secondsVocoder, sung.seconds.vocoder, nullptr);

        for (const auto& phone : sung.phones)
        {
            juce::ValueTree t (ids::phone);
            t.setProperty (ids::symbol, juce::String::fromUTF8 (phone.symbol.c_str()), nullptr);
            t.setProperty (ids::start, phone.start, nullptr);
            t.setProperty (ids::end, phone.end, nullptr);
            t.setProperty (ids::note, phone.note, nullptr);
            t.setProperty (ids::word, phone.word, nullptr);
            answer.appendChild (t, nullptr);
        }

        for (const auto& [note, text] : sung.unrecognised)
        {
            juce::ValueTree t (ids::unrecognised);
            t.setProperty (ids::note, note, nullptr);
            t.setProperty (ids::text, juce::String::fromUTF8 (text.c_str()), nullptr);
            answer.appendChild (t, nullptr);
        }
    }

    std::map<juce::String, std::unique_ptr<Singer>> singers;

    // One job at a time for now: step 5 decides how many phrases render at once (ORT has its own threads).
    juce::ThreadPool jobs { juce::ThreadPoolOptions{}.withThreadName ("Label voice job").withNumberOfThreads (1) };
    std::mutex sendLock;
    std::mutex voicesLock;
    std::map<juce::String, std::shared_ptr<const vocal::diffsinger::Voice>> voices;
};

} // namespace label::voicehost

int main (int argc, char* argv[])
{
    // ONNX Runtime's telemetry off before anything could load it (Label sets it too; see Onnx.h).
    label::voicehost::onnx::disableTelemetryBeforeLoading();

   #if JUCE_WINDOWS
    // A crash ends this process quietly: Label tells the user, not Windows.
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    #if JUCE_DEBUG
     _CrtSetReportHook (reportAndExit);
    #endif
   #endif

    juce::SystemStats::setApplicationCrashHandler ([] (void*) { writeReport ("Crashed."); });

    const juce::ScopedJuceInitialiser_GUI juceStatics; // JUCE's statics (the pipe doesn't use the message thread)

    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));

    label::voicehost::Host host;

    if (! host.initialiseFromCommandLine (args.joinIntoString (" "), label::voicehost::commandLineId, label::voicehost::silenceTimeoutMs))
        return 1; // started by hand, not by Label

   #if ! JUCE_WINDOWS
    // On macOS and Linux this helper never hears that the pipe closed (VoiceHost.cpp's ~Process
    // says why), so if Label crashes or is killed, nothing above ends it. Label ending it on
    // purpose kills it; this covers Label ending without doing so: the helper is handed to another
    // parent (launchd, init), so it notices that.
    std::thread ([label = getppid()]
    {
        while (getppid() == label && label != 1)
            std::this_thread::sleep_for (std::chrono::milliseconds (500));

        juce::Process::terminate();
    }).detach();
   #endif

    host.finished.wait (-1);
    return 0;
}
