// MIDI's Volume (CC 7) and Expression (CC 11) on every sound of Label's own (dsp/PlayedLevel): usual
// values change nothing, lower ones turn it down, a jump starts afresh at the next note, and songs
// from before format 20 that have such lanes play as they did.
#include "TestHelpers.h"
#include "daw/Instruments.h"
#include "daw/Project.h"
#include "daw/ProjectFormat.h"
#include "dsp/PlayedLevel.h"

using namespace label;
using namespace label::test;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 480;
    using M = juce::MidiMessage;

    /** An instrument played block by block, with the messages given for the start of each. */
    struct Player
    {
        te::Plugin::Ptr plugin;
        int at = 0;

        Player (te::Edit& edit, const juce::String& preset) : plugin (instruments::create (edit, preset))
        {
            REQUIRE (plugin != nullptr);
            plugin->baseClassInitialise ({ tracktion::TimePosition(), rate, block });
        }

        ~Player() { plugin->baseClassDeinitialise(); }

        /** The loudest sample over `blocks` blocks; the messages come in the first. */
        float play (std::vector<M> messages, int blocks, bool jumped = false)
        {
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> buffer (2, block);
                buffer.clear();
                te::MidiMessageArray midi;
                if (b == 0)
                    for (const auto& m : messages)
                        midi.addMidiMessage (m, 0.0, te::MPESourceID());
                midi.isAllNotesOff = jumped && b == 0;
                const auto time = tracktion::TimePosition::fromSeconds (at++ * block / rate);
                plugin->applyToBuffer ({ &buffer, 0, block, &midi, 0.0, { time, tracktion::TimeDuration::fromSeconds (block / rate) }, true, false, false, false });
                peak = juce::jmax (peak, buffer.getMagnitude (0, block));
            }
            return peak;
        }
    };

    /** A preset's loudest moment in half a second of one note, with these messages at its very start,
        or a tenth of a second before. */
    float heard (te::Edit& edit, const juce::String& preset, std::vector<M> first, bool before = false)
    {
        Player player (edit, preset);
        if (before)
        {
            player.play (std::move (first), 10);
            first.clear();
        }
        // A drum kit's snare; anything else plays the same D.
        first.push_back (M::noteOn (1, preset == "drums" || preset.startsWith ("kit-") ? 38 : 62, 0.8f));
        return player.play (std::move (first), 50);
    }
}

TEST_CASE ("every sound of Label's own hears Volume and Expression")
{
    auto song = Project::createUntitled (engine());
    auto& edit = song->getEdit();
    int checked = 0;

    for (const auto& preset : instruments::presets())
    {
        const juce::String id (preset.id);
        CAPTURE (id);
        const auto plain = heard (edit, id, {});

        if (plain < 0.0001f)
        {
            CHECK (id == "sampler"); // it has no sound until the user gives it one
            continue;
        }

        CHECK (heard (edit, id, { M::controllerEvent (1, 7, 100), M::controllerEvent (1, 11, 127) }) == doctest::Approx (plain).epsilon (0.15));
        CHECK (heard (edit, id, { M::controllerEvent (1, 7, 0) }) < plain * 0.001f);
        CHECK (heard (edit, id, { M::controllerEvent (1, 7, 50) }) == doctest::Approx (plain * 0.25f).epsilon (0.2));
        CHECK (heard (edit, id, { M::controllerEvent (1, 11, 40) }, true) < plain * 0.75f);
        ++checked;
    }

    CHECK (checked > 20);
}

TEST_CASE ("a part that ended faded out isn't silent when played again")
{
    auto song = Project::createUntitled (engine());
    Player organ (song->getEdit(), "organ");

    const auto plain = organ.play ({ M::noteOn (1, 62, 0.8f) }, 50);
    REQUIRE (plain > 0.01f);
    organ.play ({ M::controllerEvent (1, 7, 0) }, 10); // the fade's end
    CHECK (organ.play ({}, 10) < plain * 0.001f);

    // Stopped: what still rings doesn't swell up, though the level is stale.
    CHECK (organ.play ({}, 10, true) < plain * 0.001f);
    // Played again, with nothing said about the volume: the usual one.
    CHECK (organ.play ({ M::noteOn (1, 62, 0.8f) }, 50) == doctest::Approx (plain).epsilon (0.15));

    // A jump into the middle of a fade: the value there comes first, and stays.
    CHECK (organ.play ({ M::controllerEvent (1, 7, 50), M::noteOn (1, 62, 0.8f) }, 50, true) < plain * 0.4f);
}

TEST_CASE ("a Volume change glides, without a click")
{
    auto song = Project::createUntitled (engine());
    PlayedLevel level;
    level.prepare (rate, song->getEdit(), PlayedLevel::Hears::both);

    juce::AudioBuffer<float> buffer (2, 2000);
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), 1.0f, 2000);

    te::MidiMessageArray midi;
    midi.addMidiMessage (M::controllerEvent (1, 7, 0), 500.0 / rate, te::MPESourceID());
    level.apply ({ &buffer, 0, 2000, &midi, 0.0, { tracktion::TimePosition(), tracktion::TimeDuration::fromSeconds (2000 / rate) }, true, false, false, false });

    CHECK (juce::exactlyEqual (buffer.getSample (0, 499), 1.0f)); // untouched until the message
    float step = 0.0f;
    for (int i = 1; i < 2000; ++i)
        step = juce::jmax (step, std::abs (buffer.getSample (0, i) - buffer.getSample (0, i - 1)));
    CHECK (step < 0.0015f);
    CHECK (buffer.getSample (1, 1999) == doctest::Approx (0.0f));
}

TEST_CASE ("songs from before format 20 with a Volume or Expression lane play as they did")
{
    const auto older = [] (const char* clip)
    {
        return juce::JSON::parse (juce::String (R"({ "format": "label-project", "version": 19, "tempo": { "changes": [{ "beat": 0, "bpm": 120 }], "timeSignature": [4, 4] },
            "tracks": [{ "id": "1", "name": "A", "kind": "instrument", "plugins": [], "sends": [], "clips": [{ "id": "2", "type": "midi", "name": "C", "start": 0, "length": 2, "offset": 0, "notes": [])")
            + clip + "}] }] }");
    };
    const auto ignoredIn = [] (const juce::var& json, juce::var& savedAgain)
    {
        TempFolder temp;
        auto song = Project::createUntitled (engine());
        juce::StringArray warnings;
        REQUIRE (format::read (json, song->getEdit(), temp.dir, warnings).wasOk());
        savedAgain = format::write (song->getEdit(), temp.dir);
        return PlayedLevel::isIgnored (song->getEdit());
    };

    juce::var saved;
    for (const auto* lanes : { R"(, "controllers": { "cc7": [0, 60] })", R"(, "controllers": { "cc11": [0, 60] })",
                               R"(, "takes": [{ "notes": [], "controllers": { "cc7": [0, 60] } }])" })
    {
        CAPTURE (lanes);
        CHECK (ignoredIn (older (lanes), saved));
        CHECK (saved["playedLevel"].toString() == "ignored");
        CHECK (ignoredIn (saved, saved)); // and after saving and opening again
    }

    CHECK_FALSE (ignoredIn (older (R"(, "controllers": { "cc1": [0, 60] })"), saved));
    CHECK (saved["playedLevel"].isVoid());
    CHECK_FALSE (ignoredIn (saved, saved));

    // Such a song's instruments don't hear it.
    auto song = Project::createUntitled (engine());
    PlayedLevel::setIgnored (song->getEdit(), true);
    CHECK (heard (song->getEdit(), "organ", { M::controllerEvent (1, 7, 0) }) > 0.01f);
}
