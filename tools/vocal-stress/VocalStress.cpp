// VocalStress: sings a MIDI file's notes and lyrics with a UTAU voicebank on many threads at once,
// round after round, all sharing one AnalysisCache as Label's render threads share the
// VocalEngine's. Built with AddressSanitizer (see CMakeLists.txt) it stops at the first bad memory
// access and prints where it happened and where that memory came from.
//
//   VocalStress <voicebank folder> <file.mid> [bpm] [language: ja|en] [threads] [rounds] [cache MB]
//
// Defaults: 120 bpm, ja, 2 x the CPUs, 20 rounds, 512 MB (Label's limit). Each round starts with an
// empty cache (so analyses race each other, as on a song's first render); a small cache limit also
// exercises eviction. Exit code 0 if every round sang, 1 if a round sang nothing, 2 on bad arguments.

#include "vocal/core/VocalNotes.h"
#include "vocal/core/VocalRenderer.h"
#include "vocal/core/VocalScore.h"
#include "vocal/english/English.h"
#include "vocal/utau/Synthesizer.h"
#include "vocal/utau/Voicebank.h"
#include <atomic>
#include <cstdio>
#include <thread>

using namespace label::vocal;

namespace
{
    int run (const juce::StringArray& args)
    {
        if (args.size() < 2)
        {
            std::printf ("usage: VocalStress <voicebank folder> <file.mid> [bpm] [ja|en] [threads] [rounds] [cache MB]\n");
            return 2;
        }

        const juce::File folder (args[0]), midiFile (args[1]);
        const auto bpm = args.size() > 2 ? args[2].getDoubleValue() : 120.0;
        const auto language = args.size() > 3 ? args[3] : juce::String ("ja");
        const auto threads = args.size() > 4 ? args[4].getIntValue() : 2 * juce::SystemStats::getNumCpus();
        const auto rounds = args.size() > 5 ? args[5].getIntValue() : 20;
        const auto cacheMB = args.size() > 6 ? args[6].getIntValue() : 512;

        juce::String error;
        const auto bank = Voicebank::load (folder, error);
        if (bank == nullptr)
        {
            std::printf ("not a voicebank: %s\n", error.toRawUTF8());
            return 2;
        }

        juce::FileInputStream in (midiFile);
        juce::MidiFile midi;
        if (! in.openedOk() || ! midi.readFrom (in))
        {
            std::printf ("can't read %s\n", midiFile.getFullPathName().toRawUTF8());
            return 2;
        }

        const auto score = readMidiFile (midi, error);
        if (error.isNotEmpty())
        {
            std::printf ("%s\n", error.toRawUTF8());
            return 2;
        }

        // As the plugin and Label's vocal tracks do: English lyrics are sung with the bank's Japanese sounds.
        auto notes = notesInSeconds (score, bpm);
        if (language == "en")
            notes = english::toJapanese (std::move (notes), *bank);

        const auto phrases = splitPhrases (std::move (notes));
        std::printf ("%d phrases, %d threads, %d rounds, cache %d MB\n", (int) phrases.size(), threads, rounds, cacheMB);
        std::fflush (stdout);

        for (int round = 1; round <= rounds; ++round)
        {
            AnalysisCache cache ((size_t) cacheMB * 1024u * 1024u);
            std::atomic<size_t> next { 0 };
            std::atomic<int> sung { 0 };
            std::atomic<int> missingCount { 0 };
            const auto started = juce::Time::getMillisecondCounterHiRes();

            // More threads than phrases: the same phrase is sung by several threads at once
            // (each takes the next index modulo the phrase count), so every sound is asked for
            // by several threads while it is first analysed.
            const auto jobs = juce::jmax (phrases.size(), (size_t) threads);
            std::vector<std::thread> pool;

            for (int t = 0; t < threads; ++t)
                pool.emplace_back ([&]
                {
                    for (auto i = next++; i < jobs; i = next++)
                    {
                        juce::StringArray missing;
                        const auto rendered = renderPhrase (*bank, phrases[i % phrases.size()], cache, missing);

                        if (rendered.audio.getNumSamples() > 0
                            && rendered.audio.getMagnitude (0, 0, rendered.audio.getNumSamples()) > 0.001f)
                            ++sung;

                        missingCount += missing.size();
                    }
                });

            for (auto& t : pool)
                t.join();

            std::printf ("round %d: %d of %d phrases sang, %d missing lyrics, cache %.1f MB, %.1f s\n",
                         round, sung.load(), (int) jobs, missingCount.load(), (double) cache.bytesUsed() / (1024.0 * 1024.0),
                         (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0);
            std::fflush (stdout);

            if (sung.load() == 0)
                return 1;
        }

        std::printf ("done: no crash\n");
        return 0;
    }
}

namespace
{
    /** VocalStress teardown <voicebank folder> <file.mid> [bpm] [ja|en] [seconds before closing] [rounds]

        A vocal track's render cache (TrackRenderer) starts singing the song, and is closed while
        its phrases are still being sung: what happens when Label quits, a song closes or a
        Label Vocal plugin is removed mid-render. The last renderer closing also closes the
        shared VocalEngine (its render threads and analysis cache). Nothing may touch freed
        memory, and every render thread must be gone when it has closed. */
    int teardown (const juce::StringArray& args)
    {
        if (args.size() < 2)
        {
            std::printf ("usage: VocalStress teardown <voicebank folder> <file.mid> [bpm] [ja|en] [seconds] [rounds]\n");
            return 2;
        }

        const juce::File folder (args[0]), midiFile (args[1]);
        const auto bpm = args.size() > 2 ? args[2].getDoubleValue() : 120.0;
        const auto language = args.size() > 3 ? args[3] : juce::String ("ja");
        const auto seconds = args.size() > 4 ? args[4].getDoubleValue() : 2.0;
        const auto rounds = args.size() > 5 ? args[5].getIntValue() : 3;

        juce::String error;
        juce::FileInputStream in (midiFile);
        juce::MidiFile midi;
        if (! in.openedOk() || ! midi.readFrom (in))
            return 2;

        const auto score = readMidiFile (midi, error);
        juce::MessageManager::getInstance(); // this thread is the message thread

        for (int round = 1; round <= rounds; ++round)
        {
            const auto started = juce::Time::getMillisecondCounterHiRes();
            {
                auto renderer = std::make_unique<TrackRenderer>();
                const auto bank = Voicebank::load (folder, error);
                if (bank == nullptr)
                {
                    std::printf ("not a voicebank: %s\n", error.toRawUTF8());
                    return 2;
                }

                auto notes = notesInSeconds (score, bpm);
                if (language == "en")
                    notes = english::toJapanese (std::move (notes), *bank);

                renderer->setScore (bank, std::move (notes), Expression {});
                juce::Thread::sleep ((int) (seconds * 1000));

                const auto status = renderer->getStatus();
                std::printf ("round %d: closing with %d of %d phrases rendered\n", round, status.rendered, status.phrases);
                std::fflush (stdout);
            } // the renderer closes, and with it the VocalEngine (nothing else holds one)

            std::printf ("round %d: closed after %.1f s\n", round, (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0);
            std::fflush (stdout);

            // Anything still running on a closed engine's cache shows up here (AddressSanitizer).
            juce::Thread::sleep (5000);
        }

        juce::MessageManager::deleteInstance();
        std::printf ("done: no crash\n");
        return 0;
    }

    int dispatch (juce::StringArray args)
    {
        if (args[0] == "teardown")
        {
            args.remove (0);
            return teardown (args);
        }

        return run (args);
    }
}

#if JUCE_WINDOWS
int wmain (int argc, wchar_t* argv[])   // wide arguments: voicebank folders are often Japanese
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String (argv[i]));
    return dispatch (args);
}
#else
int main (int argc, char* argv[])
{
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
    return dispatch (args);
}
#endif
