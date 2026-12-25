// The voice helper (engine/voicehost; M6 step 2): LabelVoiceHost runs next to the test program,
// as it does next to Label. Checks it starts, answers from many threads, carries phrase-sized data
// quickly, and that a crash or a hang ends only the helper: the next request starts a fresh one.
#include "TestHelpers.h"

#include "vocal/core/PhraseSinger.h"
#include "voicehost/VoiceHost.h"

#include <map>
#include <thread>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <signal.h>
#endif

using namespace label;
using namespace label::test;
using namespace label::voicehost;

namespace
{
    constexpr int quick = 10000; // ms: generous for a debug build on a busy laptop

    juce::ValueTree request (const juce::Identifier& type)
    {
        juce::ValueTree r (ids::request);
        r.setProperty (ids::type, type.toString(), nullptr);
        return r;
    }

    juce::ValueTree echo (const juce::MemoryBlock& data)
    {
        auto r = request (ids::echo);
        r.setProperty (ids::data, data, nullptr);
        return r;
    }

    juce::MemoryBlock pattern (size_t bytes, int seed)
    {
        juce::MemoryBlock block (bytes);
        auto* p = static_cast<juce::uint8*> (block.getData());
        for (size_t i = 0; i < bytes; ++i)
            p[i] = (juce::uint8) ((i * 31 + (size_t) seed * 7) & 0xff);
        return block;
    }

    bool sameData (const VoiceHost::Result& r, const juce::MemoryBlock& sent)
    {
        const auto* got = r.reply[ids::data].getBinaryData();
        return got != nullptr && *got == sent;
    }

    bool processAlive (int pid)
    {
       #if JUCE_WINDOWS
        auto h = OpenProcess (SYNCHRONIZE, FALSE, (DWORD) pid);
        if (h == nullptr)
            return false;
        const auto running = WaitForSingleObject (h, 0) == WAIT_TIMEOUT;
        CloseHandle (h);
        return running;
       #else
        return kill (pid, 0) == 0;
       #endif
    }

    /** True once the process has ended (within `ms`). */
    bool ends (int pid, int ms)
    {
        for (int waited = 0; waited < ms; waited += 100)
        {
            if (! processAlive (pid))
                return true;
            juce::Thread::sleep (100);
        }
        return ! processAlive (pid);
    }

    /** Deletes the crash reports a test's deliberate crash wrote into the user's Crashes folder. */
    void removeReportsSince (juce::Time start)
    {
        auto crashes = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        crashes = crashes.getChildFile ("Application Support");
       #endif
        crashes = crashes.getChildFile ("Label/Crashes");
        for (const auto& f : crashes.findChildFiles (juce::File::findFiles, false, "voice-helper-*.txt"))
            if (f.getCreationTime() >= start - juce::RelativeTime::seconds (2))
                f.deleteFile();
    }

    void write (const juce::File& file, const char* text)
    {
        file.getParentDirectory().createDirectory();
        REQUIRE (file.replaceWithText (text, false, false, "\n"));
    }
}

TEST_CASE ("voice helper: starts on the first request and answers")
{
    VoiceHost host;
    CHECK_FALSE (host.isRunning());

    const auto r = host.request (echo (pattern (100, 1)), quick);
    REQUIRE (r.ok());
    CHECK (sameData (r, pattern (100, 1)));
    CHECK (host.isRunning());
    CHECK (host.processId() > 0);
    CHECK (host.failures() == 0);

    // Unknown requests get an answer, not silence.
    const auto unknown = host.request (request (juce::Identifier ("danceForTesting")), quick);
    CHECK_FALSE (unknown.ok());
    CHECK (unknown.error.contains ("doesn't know"));

    // stop() ends the helper process for real.
    const auto pid = host.processId();
    host.stop();
    CHECK_FALSE (host.isRunning());
    CHECK (ends (pid, 5000));
}

TEST_CASE ("voice helper: carries phrase-sized data quickly")
{
    VoiceHost host;
    REQUIRE (host.request (echo (pattern (16, 0)), quick).ok()); // started

    // A 10 s phrase at 44.1 kHz is 1.7 MB of float audio; 8 MB covers inputs and outputs with room.
    const auto big = pattern (8 * 1024 * 1024, 3);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    const auto r = host.request (echo (big), quick);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - start;

    REQUIRE (r.ok());
    CHECK (sameData (r, big));
    MESSAGE ("8 MB there and back through the voice helper's pipe: " << juce::String (ms, 1) << " ms");
    CHECK (ms < 2000);
}

TEST_CASE ("voice helper: many threads at once each get their own answer")
{
    VoiceHost host;
    std::atomic<int> right { 0 }, wrong { 0 };
    std::vector<std::thread> threads;

    for (int t = 0; t < 8; ++t)
    {
        threads.emplace_back ([&host, &right, &wrong, t]
        {
            for (int i = 0; i < 20; ++i)
            {
                const auto data = pattern ((size_t) (1000 + t * 100 + i), t * 100 + i);
                const auto r = host.request (echo (data), quick);
                (r.ok() && sameData (r, data) ? right : wrong)++;
            }
        });
    }

    for (auto& t : threads)
        t.join();

    CHECK (right == 160);
    CHECK (wrong == 0);
    CHECK (host.failures() == 0);
}

TEST_CASE ("voice helper: a crash ends only the helper; the next request starts a fresh one")
{
    const auto testStart = juce::Time::getCurrentTime();
    VoiceHost host;
    REQUIRE (host.request (echo (pattern (16, 0)), quick).ok());
    const auto first = host.processId();

    // A crashing debug helper takes a few seconds to die (its crash report loads symbols).
    const auto crashed = host.request (request (ids::crashForTesting), 30000);
    CHECK_FALSE (crashed.ok());
    CHECK (crashed.error.contains ("crashed"));
    CHECK (host.failures() == 1);
    CHECK (ends (first, 10000));

    const auto again = host.request (echo (pattern (64, 9)), quick);
    REQUIRE (again.ok());
    CHECK (sameData (again, pattern (64, 9)));
    CHECK (host.processId() != first);
    CHECK (host.failures() == 1);

    removeReportsSince (testStart);
}

TEST_CASE ("voice helper: a stuck request doesn't block others, times out, and the helper is replaced")
{
    VoiceHost host;
    REQUIRE (host.request (echo (pattern (16, 0)), quick).ok());
    const auto first = host.processId();

    // A request that never finishes, on another thread...
    VoiceHost::Result stuck;
    std::thread waiter ([&] { stuck = host.request (request (ids::hangForTesting), 3000); });

    // ...doesn't keep quick requests from being answered meanwhile.
    juce::Thread::sleep (300);
    const auto meanwhile = host.request (echo (pattern (32, 5)), quick);
    CHECK (meanwhile.ok());
    CHECK (host.processId() == first);

    waiter.join();
    CHECK_FALSE (stuck.ok());
    CHECK (stuck.error.contains ("took more than"));
    CHECK (host.failures() == 1);

    // The stuck helper is gone, not left running in the background.
    CHECK (ends (first, 8000));

    const auto again = host.request (echo (pattern (32, 6)), quick);
    REQUIRE (again.ok());
    CHECK (host.processId() != first);
}

TEST_CASE ("voice helper: shutdown stops waiting requests at once and starts no new helper")
{
    // A host quitting (or removing Label Vocal) while a DiffSinger phrase renders: the render
    // thread must stop waiting for the helper now, not when the phrase is done (REAPER, 7 Dec 2026).
    VoiceHost host;
    REQUIRE (host.request (echo (pattern (16, 0)), quick).ok());
    const auto first = host.processId();

    VoiceHost::Result stuck;
    std::atomic<juce::int64> returnedAt { 0 };
    std::thread waiter ([&] {
        stuck = host.request (request (ids::hangForTesting), 60000);
        returnedAt = juce::Time::currentTimeMillis();
    });
    juce::Thread::sleep (300);

    const auto shutAt = juce::Time::currentTimeMillis();
    host.shutdown();
    waiter.join();
    CHECK_FALSE (stuck.ok());
    CHECK (returnedAt - shutAt < 5000);

    const auto after = host.request (echo (pattern (16, 1)), quick);
    CHECK_FALSE (after.ok());
    CHECK (after.error.contains ("closing"));
    CHECK (host.processId() == 0);
    CHECK (ends (first, 8000));
}

TEST_CASE ("voice helper: closing while a helper starts doesn't wait for it")
{
    // This program, run as a helper, sleeps and never says hello (main.cpp). Starting may take 30 s
    // on a busy PC; closing Label (or the host removing the plugin) must not wait that long.
    VoiceHost host (juce::File::getSpecialLocation (juce::File::currentExecutableFile));
    VoiceHost::Result r;
    std::atomic<juce::int64> returnedAt { 0 };
    std::thread waiter ([&] {
        r = host.request (echo (pattern (16, 0)), 60000);
        returnedAt = juce::Time::currentTimeMillis();
    });
    juce::Thread::sleep (1500);
    CHECK (returnedAt == 0); // still waiting for its hello

    const auto shutAt = juce::Time::currentTimeMillis();
    host.shutdown();
    const auto shutTook = juce::Time::currentTimeMillis() - shutAt;
    waiter.join();
    CHECK (shutTook < 3000);
    CHECK (returnedAt - shutAt < 3000);
    CHECK_FALSE (r.ok());
}

TEST_CASE ("voice helper: requests in turn go one at a time, in order; a cancelled one is never sent")
{
    VoiceHost host;
    REQUIRE (host.request (echo (pattern (16, 0)), quick).ok());

    // The helper is busy for 2 s (a request that never finishes, ended by its timeout)...
    const auto start = juce::Time::currentTimeMillis();
    std::atomic<juce::int64> busyDone { 0 }, cancelledDone { 0 }, waiterDone { 0 };
    VoiceHost::Result busy, cancelledResult, waiterResult;
    std::thread first ([&] { busy = host.requestInTurn (request (ids::hangForTesting), 2000, nullptr); busyDone = juce::Time::currentTimeMillis(); });
    juce::Thread::sleep (200);

    // ...so these wait their turn: one is cancelled while it waits, the other is answered after.
    std::atomic<bool> cancel { false };
    std::thread second ([&] { cancelledResult = host.requestInTurn (echo (pattern (16, 1)), quick, &cancel); cancelledDone = juce::Time::currentTimeMillis(); });
    juce::Thread::sleep (100);
    std::thread third ([&] { waiterResult = host.requestInTurn (echo (pattern (16, 2)), quick, nullptr); waiterDone = juce::Time::currentTimeMillis(); });
    juce::Thread::sleep (300);
    const auto cancelledAt = juce::Time::currentTimeMillis();
    cancel = true;

    first.join();
    second.join();
    third.join();

    CHECK_FALSE (busy.ok());
    CHECK_FALSE (cancelledResult.ok());
    CHECK (cancelledDone - cancelledAt < 500);   // left the queue at once, not after the busy one
    CHECK (cancelledDone < busyDone);
    REQUIRE (waiterResult.ok());                  // answered, in its turn, by a fresh helper
    CHECK (sameData (waiterResult, pattern (16, 2)));
    CHECK (waiterDone >= busyDone);
    CHECK (waiterDone - start < 15000);
}

TEST_CASE ("voice helper: shutdown also releases requests waiting their turn")
{
    VoiceHost host;
    REQUIRE (host.request (echo (pattern (16, 0)), quick).ok());

    VoiceHost::Result busy, waiting;
    std::thread first ([&] { busy = host.requestInTurn (request (ids::hangForTesting), 60000, nullptr); });
    juce::Thread::sleep (200);
    std::thread second ([&] { waiting = host.requestInTurn (echo (pattern (16, 3)), quick, nullptr); });
    juce::Thread::sleep (200);

    const auto shutAt = juce::Time::currentTimeMillis();
    host.shutdown();
    first.join();
    second.join();

    CHECK_FALSE (busy.ok());
    CHECK_FALSE (waiting.ok());
    CHECK (waiting.error.contains ("closing"));
    CHECK (juce::Time::currentTimeMillis() - shutAt < 5000);
}

TEST_CASE ("voice helper: loads and unloads DiffSinger voices; a broken voice says why")
{
    TempFolder temp;
    const auto voice = temp.dir.getChildFile ("Helper Singer");
    write (voice.getChildFile ("character.yaml"), "name: Helper Singer\nsinger_type: diffsinger\n");
    write (voice.getChildFile ("dsconfig.yaml"), "phonemes: phonemes.txt\nacoustic: acoustic.onnx\n");
    write (voice.getChildFile ("phonemes.txt"), "SP\nAP\na\n");
    write (voice.getChildFile ("dsdict.yaml"), "symbols:\n  - {symbol: a, type: vowel}\nentries:\n  - {grapheme: a, phonemes: [a]}\n");
    write (voice.getChildFile ("acoustic.onnx"), "placeholder");

    VoiceHost host;
    auto load = request (ids::load);
    load.setProperty (ids::voice, voice.getFullPathName(), nullptr);
    load.setProperty (ids::language, "ja", nullptr);

    const auto loaded = host.request (load, quick);
    REQUIRE (loaded.ok());
    CHECK (loaded.reply[ids::name].toString() == "Helper Singer");

    auto list = host.request (request (ids::loaded), quick);
    REQUIRE (list.ok());
    CHECK (list.reply.getNumChildren() == 1);

    auto unload = request (ids::unload);
    unload.setProperty (ids::voice, voice.getFullPathName(), nullptr);
    unload.setProperty (ids::language, "ja", nullptr);
    REQUIRE (host.request (unload, quick).ok());
    list = host.request (request (ids::loaded), quick);
    CHECK (list.reply.getNumChildren() == 0);

    // The loader's own message comes back to Label as it is.
    voice.getChildFile ("acoustic.onnx").deleteFile();
    const auto broken = host.request (load, quick);
    CHECK_FALSE (broken.ok());
    CHECK (broken.error.contains ("acoustic model"));
    CHECK (host.failures() == 0);
}

TEST_CASE ("voice helper: a missing helper program is reported, not a hang")
{
    VoiceHost host (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("no-such-helper.exe"));
    const auto r = host.request (echo (pattern (8, 0)), quick);
    CHECK_FALSE (r.ok());
    CHECK (r.error.contains ("missing"));
}

//==============================================================================
// ONNX Runtime in the helper (M6 step 1, Microsoft's official 1.32.0 build for now: see
// cmake/onnxruntime). The model is tests/fixtures/onnx/add-mul.onnx, copied next to the tests.
namespace
{
    juce::File testModel()
    {
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("add-mul.onnx");
    }

    template <typename T>
    juce::ValueTree tensor (const char* name, const char* dtype, const char* shape, std::vector<T> values)
    {
        juce::ValueTree t (ids::tensor);
        t.setProperty (ids::name, name, nullptr);
        t.setProperty (ids::dtype, dtype, nullptr);
        t.setProperty (ids::shape, shape, nullptr);
        t.setProperty (ids::data, juce::MemoryBlock (values.data(), values.size() * sizeof (T)), nullptr);
        return t;
    }

    template <typename T>
    std::vector<T> valuesOf (const juce::ValueTree& reply, const char* name)
    {
        for (const auto& t : reply)
            if (t.hasType (ids::tensor) && t[ids::name].toString() == name)
                if (const auto* data = t[ids::data].getBinaryData())
                    return std::vector<T> (static_cast<const T*> (data->getData()), static_cast<const T*> (data->getData()) + data->getSize() / sizeof (T));

        return {};
    }

    juce::ValueTree runRequest (std::initializer_list<juce::ValueTree> inputs, juce::File model = testModel())
    {
        auto r = request (ids::run);
        r.setProperty (ids::model, model.getFullPathName(), nullptr);
        for (const auto& t : inputs)
            r.appendChild (t, nullptr);
        return r;
    }
}

TEST_CASE ("voice helper: runs an ONNX model, with ONNX Runtime's telemetry switched off")
{
    REQUIRE (testModel().existsAsFile());
    VoiceHost host;

    const auto info = host.request (request (ids::onnx), quick);
    REQUIRE (info.ok());
    CHECK (info.reply[ids::ortVersion].toString() == "1.32.0");
    CHECK (info.reply[ids::telemetryVariable].toString() == "1"); // ORT_DISABLE_TELEMETRY in the helper
    CHECK ((bool) info.reply[ids::telemetryEventsOff]);            // DisableTelemetryEvents was called

    const auto r = host.request (runRequest ({ tensor<float> ("x", "float", "1,3", { 1, 2, 3 }),
                                               tensor<float> ("y", "float", "1,3", { 4, 5, 6 }),
                                               tensor<int64_t> ("n", "int64", "1", { 42 }) }), quick);
    REQUIRE (r.ok());
    CHECK (valuesOf<float> (r.reply, "sum") == std::vector<float> { 5, 7, 9 });
    CHECK (valuesOf<float> (r.reply, "product") == std::vector<float> { 4, 10, 18 });
    CHECK (valuesOf<int64_t> (r.reply, "same") == std::vector<int64_t> { 42 });

    // The model stays loaded: a second run gives the same answer.
    const auto again = host.request (runRequest ({ tensor<float> ("x", "float", "1,3", { 0.5f, 0, -1 }),
                                                   tensor<float> ("y", "float", "1,3", { 2, 3, 4 }),
                                                   tensor<int64_t> ("n", "int64", "1", { -7 }) }), quick);
    REQUIRE (again.ok());
    CHECK (valuesOf<float> (again.reply, "product") == std::vector<float> { 1, 0, -4 });
}

TEST_CASE ("voice helper: wrong model inputs are refused with a reason, and the helper carries on")
{
    VoiceHost host;

    const auto missing = host.request (runRequest ({ tensor<float> ("x", "float", "1,3", { 1, 2, 3 }),
                                                     tensor<int64_t> ("n", "int64", "1", { 1 }) }), quick);
    CHECK_FALSE (missing.ok());
    CHECK (missing.error.contains ("needs an input \"y\""));

    const auto extra = host.request (runRequest ({ tensor<float> ("x", "float", "1,3", { 1, 2, 3 }),
                                                   tensor<float> ("y", "float", "1,3", { 1, 2, 3 }),
                                                   tensor<int64_t> ("n", "int64", "1", { 1 }),
                                                   tensor<float> ("z", "float", "1", { 1 }) }), quick);
    CHECK_FALSE (extra.ok());
    CHECK (extra.error.contains ("no input \"z\""));

    const auto wrongSize = host.request (runRequest ({ tensor<float> ("x", "float", "1,3", { 1, 2 }),
                                                       tensor<float> ("y", "float", "1,3", { 1, 2, 3 }),
                                                       tensor<int64_t> ("n", "int64", "1", { 1 }) }), quick);
    CHECK_FALSE (wrongSize.ok());
    CHECK (wrongSize.error.contains ("bytes"));

    const auto noModel = host.request (runRequest ({}, testModel().getSiblingFile ("no-such-model.onnx")), quick);
    CHECK_FALSE (noModel.ok());
    CHECK (noModel.error.contains ("missing"));

    CHECK (host.failures() == 0); // all answered, none crashed the helper
    CHECK (host.request (echo (pattern (8, 1)), quick).ok());
}

// For the privacy checks (docs/plan-m6.md): keeps a helper running models for 15 s, so its network
// connections and the events ONNX Runtime writes can be watched from outside. Not part of normal
// runs: LabelTests -tc="voice helper: (watch)*" --no-skip
TEST_CASE ("voice helper: (watch) runs models for 15 seconds" * doctest::skip())
{
    VoiceHost host;
    REQUIRE (host.request (request (ids::onnx), quick).ok());
    MESSAGE ("helper pid " << host.processId());
    juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("label-voicehost-pid.txt").replaceWithText (juce::String (host.processId()));

    const auto end = juce::Time::getMillisecondCounter() + 15000;
    int runs = 0;

    while (juce::Time::getMillisecondCounter() < end)
    {
        const auto r = host.request (runRequest ({ tensor<float> ("x", "float", "1,3", { 1, 2, 3 }),
                                                   tensor<float> ("y", "float", "1,3", { 4, 5, 6 }),
                                                   tensor<int64_t> ("n", "int64", "1", { 1 }) }), quick);
        REQUIRE (r.ok());
        ++runs;
        juce::Thread::sleep (50);
    }

    MESSAGE (runs << " model runs");
}

// A real DiffSinger voice the user installed sings through the helper (never in the repository):
// LABEL_DIAGNOSE_DS=<voice folder> [LABEL_DIAGNOSE_DS_OUT=<folder for the WAVs>]. The opening of
// "Sakura Sakura" (traditional), at full quality and at a draft quality, with the time per model.
TEST_CASE ("voice helper: a real DiffSinger voice sings (LABEL_DIAGNOSE_DS)")
{
    const auto voicePath = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_DS", {});

    if (voicePath.isEmpty())
        return;

    const juce::File out (juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_DS_OUT",
                              juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("label-ds").getFullPathName()));
    out.createDirectory();

    // さくら さくら: A A B, A A B (one beat = 0.5 s), from 1 s. With LABEL_DIAGNOSE_DS_LANGUAGE=en,
    // English words to the same tune.
    struct N { double start, end; int pitch; const char* lyric; };
    const auto language = juce::SystemStats::getEnvironmentVariable ("LABEL_DIAGNOSE_DS_LANGUAGE", "ja");
    const std::vector<N> japanese { { 1.0, 1.5, 69, "さ" }, { 1.5, 2.0, 69, "く" }, { 2.0, 3.0, 71, "ら" },
                                    { 3.0, 3.5, 69, "さ" }, { 3.5, 4.0, 69, "く" }, { 4.0, 5.0, 71, "ら" } };
    const std::vector<N> english { { 1.0, 1.5, 69, "sing" }, { 1.5, 2.0, 69, "a" }, { 2.0, 3.0, 71, "song" },
                                   { 3.0, 3.5, 69, "now" }, { 3.5, 4.0, 69, "sing" }, { 4.0, 5.0, 71, "for" } };
    const auto& line = language == "en" ? english : japanese;

    VoiceHost host;

    std::map<std::string, float> rmsOf;
    std::map<std::string, std::vector<float>> renders, pitchOf;
    std::map<std::string, juce::String> timingOf;

    for (const auto& [label, acousticSteps, pitchSteps, volumeDb] : { std::tuple { "full", 20, 10, 0.0 }, std::tuple { "draft", 6, 4, 0.0 },
                                                                      std::tuple { "draft-12dB", 6, 4, -12.0 }, std::tuple { "draft-again", 6, 4, 0.0 } })
    {
        auto r = request (ids::sing);
        r.setProperty (ids::voice, voicePath, nullptr);
        r.setProperty (ids::language, language, nullptr);
        r.setProperty (ids::acousticSteps, acousticSteps, nullptr);
        r.setProperty (ids::pitchSteps, pitchSteps, nullptr);

        if (volumeDb != 0.0)
        {
            // The Volume lane across the whole phrase: Adachi Rei DS has no energy curve, so it is plain gain.
            const double points[] { 0.0, volumeDb, 10.0, volumeDb };
            juce::ValueTree curve (ids::curve);
            curve.setProperty (ids::param, "volume", nullptr);
            curve.setProperty (ids::data, juce::MemoryBlock (points, sizeof (points)), nullptr);
            r.appendChild (curve, nullptr);
        }

        for (const auto& n : line)
        {
            juce::ValueTree note (ids::note);
            note.setProperty (ids::start, n.start, nullptr);
            note.setProperty (ids::end, n.end, nullptr);
            note.setProperty (ids::pitch, n.pitch, nullptr);
            note.setProperty (ids::lyric, juce::String::fromUTF8 (n.lyric), nullptr);
            r.appendChild (note, nullptr);
        }

        const auto started = juce::Time::getMillisecondCounterHiRes();
        const auto sung = host.request (r, 300000);
        const auto took = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
        REQUIRE_MESSAGE (sung.ok(), sung.error);

        const auto* data = sung.reply[ids::audio].getBinaryData();
        REQUIRE (data != nullptr);
        const auto samples = (int) (data->getSize() / sizeof (float));
        const auto rate = (double) sung.reply[ids::sampleRate];
        const auto* s = static_cast<const float*> (data->getData());
        float peak = 0;
        for (int i = 0; i < samples; ++i)
            peak = juce::jmax (peak, std::abs (s[i]));

        MESSAGE (juce::String (label) << ": " << juce::String (samples / rate, 2) << " s of audio in " << juce::String (took, 2) << " s"
                 << " (duration " << juce::String ((double) sung.reply[ids::secondsDuration], 2)
                 << ", pitch " << juce::String ((double) sung.reply[ids::secondsPitch], 2)
                 << ", acoustic " << juce::String ((double) sung.reply[ids::secondsAcoustic], 2)
                 << ", vocoder " << juce::String ((double) sung.reply[ids::secondsVocoder], 2) << "), starts at "
                 << juce::String ((double) sung.reply[ids::start], 3) << " s, peak " << juce::String (peak, 3));

        juce::String phones;
        for (const auto& c : sung.reply)
            if (c.hasType (ids::phone))
                phones << c[ids::symbol].toString() << "@" << juce::String ((double) c[ids::start], 2) << " ";
        MESSAGE ("phonemes: " << phones);

        CHECK (samples > rate * 4.0);
        CHECK (peak > 0.01f);

        double sum = 0;
        for (int i = 0; i < samples; ++i)
            sum += (double) s[i] * s[i];
        rmsOf[label] = (float) std::sqrt (sum / juce::jmax (1, samples));
        renders[label].assign (s, s + samples);

        if (const auto* line = sung.reply[ids::pitch].getBinaryData())
            pitchOf[label].assign (static_cast<const float*> (line->getData()), static_cast<const float*> (line->getData()) + line->getSize() / sizeof (float));

        juce::StringArray timing;
        for (const auto& c : sung.reply)
            if (c.hasType (ids::phone))
                timing.add (juce::String ((double) c[ids::start], 4));
        timingOf[label] = timing.joinIntoString (",");

        juce::AudioBuffer<float> buffer (1, samples);
        buffer.copyFrom (0, 0, s, samples);
        const auto file = out.getChildFile (juce::String ("sakura-") + label + ".wav");
        file.deleteFile();
        juce::WavAudioFormat wav;
        if (auto stream = file.createOutputStream())
        {
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rate, 1, 24, {}, 0));
            REQUIRE (writer != nullptr);
            stream.release();
            writer->writeFromAudioSampleBuffer (buffer, 0, samples);
        }
        MESSAGE ("wrote " << file.getFullPathName());
    }

    // Diffusion starts from noise, so two renders differ a little; -12 dB is a quarter of the level.
    const auto drop = 20.0 * std::log10 (rmsOf["draft-12dB"] / rmsOf["draft"]);
    MESSAGE ("Volume lane at -12 dB: the phrase came out " << juce::String (drop, 1) << " dB");
    CHECK (drop == doctest::Approx (-12.0).epsilon (0.1));

    // How much two renders of the same phrase differ (diffusion starts from random noise): the
    // difference signal against the signal, and the loudness envelope (50 ms windows) side by side.
    const auto& one = renders["draft"];
    const auto& two = renders["draft-again"];
    REQUIRE (one.size() == two.size());
    double signal = 0, difference = 0, worstWindowDb = 0;
    const size_t window = 2205;

    for (size_t i = 0; i < one.size(); ++i)
    {
        signal += (double) one[i] * one[i];
        difference += (double) (one[i] - two[i]) * (one[i] - two[i]);
    }

    for (size_t w = 0; w + window <= one.size(); w += window)
    {
        double a = 0, b = 0;
        for (size_t i = w; i < w + window; ++i)
        {
            a += (double) one[i] * one[i];
            b += (double) two[i] * two[i];
        }
        if (a > 1e-6 * window && b > 1e-6 * window) // where something is sung
            worstWindowDb = juce::jmax (worstWindowDb, std::abs (10.0 * std::log10 (a / b)));
    }

    MESSAGE ("two draft renders of the same phrase: bit-identical " << juce::String (one == two ? "yes" : "no")
             << ", difference " << juce::String (10.0 * std::log10 (difference / signal + 1e-30), 1) << " dB below the signal"
             << ", loudness envelope within " << juce::String (worstWindowDb, 2) << " dB everywhere");

    // What a golden test can hold a DiffSinger render to: the timing (the duration model has no
    // randomness), the pitch line (within some cents), the overall loudness (within some dB).
    const auto& p1 = pitchOf["draft"];
    const auto& p2 = pitchOf["draft-again"];
    REQUIRE (p1.size() == p2.size());
    double worstCents = 0, sumCents = 0;
    for (size_t i = 0; i < p1.size(); ++i)
    {
        worstCents = juce::jmax (worstCents, 100.0 * std::abs (p1[i] - p2[i]));
        sumCents += 100.0 * std::abs (p1[i] - p2[i]);
    }

    const auto loudnessDb = 20.0 * std::log10 (rmsOf["draft-again"] / rmsOf["draft"]);
    MESSAGE ("phoneme timing identical: " << juce::String (timingOf["draft"] == timingOf["draft-again"] ? "yes" : "no")
             << "; pitch line differs by " << juce::String (sumCents / juce::jmax ((size_t) 1, p1.size()), 1) << " cents on average, "
             << juce::String (worstCents, 1) << " at most; overall loudness by " << juce::String (loudnessDb, 2) << " dB");
    CHECK (timingOf["draft"] == timingOf["draft-again"]);

    // An audition (Vocal Pro step 5): one note at the fewest steps, as TrackRenderer::audition asks
    // for it while a note is dragged. Over toneAfterMs (300 ms), a tone stands in the first time.
    for (const auto* label : { "audition", "audition-again" })
    {
        auto r = request (ids::sing);
        r.setProperty (ids::voice, voicePath, nullptr);
        r.setProperty (ids::language, language, nullptr);
        r.setProperty (ids::acousticSteps, vocal::diffSingerSteps (vocal::RenderQuality::audition, true), nullptr);
        r.setProperty (ids::pitchSteps, vocal::diffSingerSteps (vocal::RenderQuality::audition, false), nullptr);

        for (const auto& n : vocal::auditionPhrase (69, line.front().lyric, 0.42))
        {
            juce::ValueTree note (ids::note);
            note.setProperty (ids::start, n.start, nullptr);
            note.setProperty (ids::end, n.end, nullptr);
            note.setProperty (ids::pitch, n.pitch, nullptr);
            note.setProperty (ids::lyric, n.lyric, nullptr);
            r.appendChild (note, nullptr);
        }

        const auto started = juce::Time::getMillisecondCounterHiRes();
        const auto sung = host.request (r, 60000);
        REQUIRE_MESSAGE (sung.ok(), sung.error);
        MESSAGE (juce::String (label) << ": one note in " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - started) << " ms");
    }

    // Golden check, with tolerances (M6 step 7): diffusion starts from noise and ONNX Runtime can't
    // seed it, so renders are never bit-identical. The first run with LABEL_DS_GOLDEN=<folder>
    // saves a reference; later runs must keep its phoneme timing exactly, its pitch line within twice
    // the voice's own render-to-render variation (at least 15 cents) on average and its loudness within
    // 2 dB (measured on the laptop, 6 Dec 2026, Adachi Rei DS: 4.6-9.2 cents and 0.1-1.2 dB between
    // renders; 10 Dec, CHiAKi: about 32 cents). The reference stays on this machine: it comes
    // from the user's own voice, which can't be in the repository.
    const auto goldenDir = juce::SystemStats::getEnvironmentVariable ("LABEL_DS_GOLDEN", {});

    if (goldenDir.isNotEmpty())
    {
        // Japanese keeps the name earlier references were saved under.
        const auto file = juce::File (goldenDir).getChildFile (juce::File (voicePath).getFileName() + " - sakura draft"
                                                               + (language == "ja" ? juce::String() : " (" + language + ")") + ".json");
        juce::DynamicObject::Ptr now = new juce::DynamicObject();
        now->setProperty ("timing", timingOf["draft"]);
        now->setProperty ("rms", rmsOf["draft"]);
        juce::Array<juce::var> line;
        for (auto v : pitchOf["draft"])
            line.add (std::round (v * 100.0f) / 100.0f);
        now->setProperty ("pitch", line);

        if (! file.existsAsFile())
        {
            file.getParentDirectory().createDirectory();
            file.replaceWithText (juce::JSON::toString (juce::var (now.get())));
            MESSAGE ("saved a golden reference: " << file.getFullPathName());
        }
        else
        {
            const auto golden = juce::JSON::parse (file);
            CHECK (golden["timing"].toString() == timingOf["draft"]);
            const auto* goldenLine = golden["pitch"].getArray();
            REQUIRE (goldenLine != nullptr);
            REQUIRE ((size_t) goldenLine->size() == pitchOf["draft"].size());
            double cents = 0;
            for (int i = 0; i < goldenLine->size(); ++i)
                cents += 100.0 * std::abs ((double) (*goldenLine)[i] - pitchOf["draft"][(size_t) i]);
            cents /= juce::jmax (1, goldenLine->size());
            const auto loudness = 20.0 * std::log10 (rmsOf["draft"] / (double) golden["rms"]);
            // Voices differ in how much their pitch model varies between renders (Adachi Rei DS 5-9
            // cents, CHiAKi about 32): allowed is twice what this voice just varied between its two
            // drafts, never less than 15 cents. A real regression (a wrong note) is hundreds.
            const auto allowedCents = juce::jmax (15.0, 2.0 * sumCents / juce::jmax ((size_t) 1, p1.size()));
            MESSAGE ("against the golden reference: pitch " << juce::String (cents, 1) << " cents on average (allowed "
                     << juce::String (allowedCents, 1) << "), loudness " << juce::String (loudness, 2) << " dB");
            CHECK (cents < allowedCents);
            CHECK (std::abs (loudness) < 2.0);
        }
    }
}
