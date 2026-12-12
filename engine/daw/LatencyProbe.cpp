#include "daw/LatencyProbe.h"
#include "daw/MidiInput.h"
#include <algorithm>

namespace label::latency
{

namespace
{
    constexpr float heardDb = -50.0f;      // a note's first block is well above this
    constexpr float quietDb = -70.0f;      // and the song is quieter than this before one
    constexpr double giveUpMs = 2000.0;
    constexpr int pitch = 72;              // C5: quick to speak on most instruments

    double now() { return juce::Time::getMillisecondCounterHiRes(); }

    float loudest (te::LevelMeasurer::Client& client)
    {
        auto db = client.getAndClearAudioLevel (0).dB;
        if (client.getNumChannelsUsed() > 1)
            db = std::max (db, client.getAndClearAudioLevel (1).dB);
        return db;
    }

    /** Waits until the output has been quiet for 100 ms (at most a second). */
    bool waitForQuiet (te::LevelMeasurer::Client& client)
    {
        const auto end = now() + 1000.0;
        auto quietSince = now();
        while (now() < end)
        {
            if (loudest (client) > quietDb)
                quietSince = now();
            else if (now() - quietSince >= 100.0)
                return true;
            juce::Thread::sleep (2);
        }
        return false;
    }
}

double Result::median() const
{
    if (engineMs.empty())
        return 0;
    auto sorted = engineMs;
    std::sort (sorted.begin(), sorted.end());
    return sorted[sorted.size() / 2];
}

double Result::worst() const
{
    return engineMs.empty() ? 0 : *std::max_element (engineMs.begin(), engineMs.end());
}

void measure (te::Engine& engine, std::function<te::LevelMeasurer*()> master, double outputMs, int notes,
              std::shared_ptr<bool> alive, std::function<void (Result)> done)
{
    auto* meter = master();
    if (meter == nullptr)
    {
        Result none;
        none.error = "No audio output is open.";
        done (none);
        return;
    }

    // Its own meter on the master output, so the transport's meter keeps its readings. Shared:
    // a meter that goes away with its context only forgets it.
    auto client = std::make_shared<te::LevelMeasurer::Client>();
    meter->addClient (*client);

    juce::Thread::launch ([&engine, master, meter, client, outputMs, notes, alive, done]
    {
        Result result;
        result.outputMs = outputMs;

        for (int i = 0; i < notes && result.error.isEmpty(); ++i)
        {
            if (! waitForQuiet (*client))
            {
                result.error = "Label isn't quiet: stop the song (and let notes fade) first.";
                break;
            }

            const auto played = now();
            midiinput::playNote (engine, pitch, 0.9f);

            double heard = -1;
            while (now() - played < giveUpMs)
            {
                if (loudest (*client) > heardDb)
                {
                    heard = now();
                    break;
                }
                juce::Thread::sleep (1);
            }

            midiinput::playNote (engine, pitch, 0.0f);

            if (heard < 0)
                result.error = "No sound came out: does the selected track's instrument make sound?";
            else
                result.engineMs.push_back (heard - played);

            juce::Thread::sleep (250);   // let it fade
        }

        juce::MessageManager::callAsync ([master, meter, client, alive, done, result]
        {
            if (! *alive)
                return;
            if (master() == meter)   // still the song's meter (else it went, and forgot the client)
                meter->removeClient (*client);
            done (result);
        });
    });
}

} // namespace label::latency
