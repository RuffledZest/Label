// Effect presets (mixing step 2b, daw/Presets): save, list, load and apply an effect's settings;
// what a preset leaves out (this copy's id, bypass, window, automation); defaults for the rest.
#include "TestHelpers.h"
#include "daw/BuiltInPresets.h"
#include "daw/Effects.h"
#include "daw/Instruments.h"
#include "daw/Presets.h"
#include "daw/Project.h"

using namespace label;
using namespace label::test;

namespace
{
    te::AutomatableParameter& firstParam (te::Plugin& p) { return *p.getAutomatableParameters()[0]; }

    void set (te::AutomatableParameter& param, float value)
    {
        param.setParameter (value, juce::sendNotificationSync);
    }
}

TEST_CASE ("presets: an effect's settings are saved by name and come back")
{
    auto song = Project::createUntitled (engine());
    auto eq = effects::create (song->getEdit(), "eq");
    REQUIRE (eq != nullptr);
    presets::folderFor (*eq).deleteRecursively();

    auto& gain = firstParam (*eq);
    const auto range = gain.getValueRange();
    const auto saved = range.getStart() + range.getLength() * 0.8f;
    const auto other = range.getStart() + range.getLength() * 0.2f;

    set (gain, saved);
    REQUIRE (presets::save (*eq, "Bright", false).wasOk());
    CHECK (presets::list (*eq) == juce::StringArray { "Bright" });

    // A name in use needs overwrite; an empty one is refused.
    CHECK (presets::save (*eq, "Bright", false).getErrorMessage().startsWith ("exists:"));
    CHECK (presets::save (*eq, "Bright", true).wasOk());
    CHECK (presets::save (*eq, "  ", false).failed());

    set (gain, other);
    const auto settings = presets::load (*eq, "Bright");
    REQUIRE (settings.isValid());
    presets::apply (*eq, settings);
    CHECK (gain.getCurrentValue() == doctest::Approx (saved));

    // Another kind of effect has its own folder: no "Bright" there.
    auto reverb = effects::create (song->getEdit(), "reverb");
    CHECK_FALSE (presets::load (*reverb, "Bright").isValid());
    CHECK (presets::folderFor (*reverb) != presets::folderFor (*eq));

    CHECK (presets::remove (*eq, "Bright").wasOk());
    CHECK (presets::list (*eq).isEmpty());
    CHECK (presets::remove (*eq, "Bright").failed());
}

TEST_CASE ("presets: settings leave out this copy's id, bypass and automation; missing parameters go to their defaults")
{
    auto song = Project::createUntitled (engine());
    auto delay = effects::create (song->getEdit(), "delay");
    REQUIRE (delay != nullptr);
    auto& param = firstParam (*delay);
    const auto range = param.getValueRange();

    set (param, range.getStart() + range.getLength() * 0.7f);
    delay->setEnabled (false);
    param.getCurve().addPoint (tracktion::TimePosition::fromSeconds (1.0), range.getEnd(), 0.0f, nullptr);

    const auto settings = presets::settingsOf (*delay);
    CHECK_FALSE (settings.hasProperty (te::IDs::id));
    CHECK_FALSE (settings.hasProperty (te::IDs::enabled));
    CHECK (settings.getNumChildren() == 0); // no curves

    // Applying settings changes the settings only: the copy stays bypassed, keeps its curve.
    presets::apply (*delay, settings);
    CHECK_FALSE (delay->isEnabled());
    CHECK (param.getCurve().getNumPoints() == 1);

    // A parameter the settings don't mention goes to its default.
    if (const auto byDefault = param.getDefaultValue())
    {
        param.getCurve().clear (nullptr);
        set (param, range.getStart() + range.getLength() * 0.3f);
        presets::apply (*delay, juce::ValueTree (settings.getType()));
        CHECK (param.getCurrentValue() == doctest::Approx (*byDefault));
    }
}

TEST_CASE ("presets: settings from one synth sound make another the same, plain settings included")
{
    // Two of Label's instrument sounds (4OSC with different wave shapes, voices, chorus...):
    // one's settings applied to the other leave nothing of the other behind.
    auto song = Project::createUntitled (engine());
    auto from = instruments::create (song->getEdit(), "keys");
    auto to = instruments::create (song->getEdit(), "pad");
    REQUIRE (from != nullptr);
    REQUIRE (to != nullptr);

    const auto wanted = presets::settingsOf (*from);
    REQUIRE_FALSE (wanted.isEquivalentTo (presets::settingsOf (*to)));

    // Every parameter ends where the source's is, and every saved setting is there. (A parameter
    // moved back to its default writes that default out, so the trees can differ in properties
    // that hold defaults; what plays is the parameters and the settings.)
    presets::apply (*to, wanted);
    const auto got = presets::settingsOf (*to);
    for (int i = 0; i < wanted.getNumProperties(); ++i)
    {
        const auto property = wanted.getPropertyName (i);
        CAPTURE (property.toString());
        CHECK (got[property].toString() == wanted[property].toString());
    }
    for (auto* param : from->getAutomatableParameters())
    {
        CAPTURE (param->paramID);
        auto* other = to->getAutomatableParameterByID (param->paramID).get();
        REQUIRE (other != nullptr);
        CHECK (other->getCurrentValue() == doctest::Approx (param->getCurrentValue()));
    }
    for (int i = 0; i < got.getNumProperties(); ++i) // nothing of the other sound is left
        if (const auto property = got.getPropertyName (i); ! wanted.hasProperty (property))
        {
            CAPTURE (property.toString());
            bool isParameterAtDefault = false;
            for (auto* param : to->getAutomatableParameters())
                if (const auto byDefault = param->getDefaultValue(); byDefault && (float) got[property] == doctest::Approx (*byDefault))
                    isParameterAtDefault = true;
            CHECK (isParameterAtDefault);
        }
}

TEST_CASE ("built-in presets: every effect has some, each naming real parameters with values in range")
{
    auto song = Project::createUntitled (engine());

    for (const auto& type : effects::list())
    {
        CAPTURE (type.id);
        auto plugin = effects::create (song->getEdit(), type.id);
        REQUIRE (plugin != nullptr);
        const auto& list = presets::builtInsFor (*plugin);

        if (juce::String (type.id) == "pitch") // one knob
        {
            CHECK (list.empty());
            continue;
        }

        CHECK (list.size() >= 3);
        juce::StringArray names;

        for (const auto& preset : list)
        {
            CAPTURE (preset.name);
            CHECK (names.addIfNotAlreadyThere (preset.name));

            for (const auto& [id, value] : preset.values)
            {
                CAPTURE (id);
                auto param = plugin->getAutomatableParameterByID (id);
                REQUIRE (param != nullptr);
                CHECK (value >= param->getValueRange().getStart());
                CHECK (value <= param->getValueRange().getEnd());
            }

            // Every parameter has a value, given or its default, so nothing of the last sound is left.
            CHECK ((int) presets::builtInValues (*plugin, preset.name).size() == plugin->getAutomatableParameters().size());
        }

        CHECK (presets::builtInValues (*plugin, "No such preset").empty());
    }

    auto synth = instruments::create (song->getEdit(), "keys");
    CHECK (presets::builtInsFor (*synth).empty());
}

TEST_CASE ("built-in presets: picking one doesn't make a sound jump in level")
{
    // Noise with a slow swell, as loud as a normal track, through each preset meant for a whole sound.
    TempFolder temp;
    juce::AudioBuffer<float> sound (2, 48000 * 4);
    juce::Random random (7);
    float smooth = 0;
    for (int i = 0; i < sound.getNumSamples(); ++i)
    {
        smooth += 0.15f * (random.nextFloat() * 2.0f - 1.0f - smooth);
        const auto x = smooth * (0.7f + 0.3f * std::sin ((float) i * 0.0004f));
        sound.setSample (0, i, x);
        sound.setSample (1, i, x);
    }
    const auto file = temp.dir.getChildFile ("Noise.wav");
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (sound, 0, sound.getNumSamples()));
    }

    int renders = 0;
    const auto levelWith = [&] (const juce::String& effect, const juce::String& preset)
    {
        auto song = Project::createUntitled (engine());
        juce::StringArray errors;
        REQUIRE (song->importAudio ({ file }, nullptr, {}, errors).size() == 1);
        auto* track = te::getAudioTracks (song->getEdit())[0];
        if (effect.isNotEmpty())
        {
            auto plugin = effects::create (song->getEdit(), effect);
            for (const auto& [id, value] : presets::builtInValues (*plugin, preset))
                CHECK (effects::setParameter (*plugin, id, value));
            instruments::appendUserPlugin (*track, plugin);
        }
        const auto out = temp.dir.getChildFile ("out " + juce::String (++renders) + ".wav");
        REQUIRE (te::Renderer::renderToFile (song->getEdit(), out, false));
        const auto audio = readAudio (out);
        return juce::Decibels::gainToDecibels (audio.getRMSLevel (0, 24000, 48000 * 3));
    };

    const auto dry = levelWith ({}, {});
    auto song = Project::createUntitled (engine());

    for (const juce::String effect : { "eq", "compressor", "limiter", "reverb", "delay", "chorus", "phaser", "gate", "deesser", "saturation" })
        for (const auto& name : presets::builtInNames (*effects::create (song->getEdit(), effect)))
        {
            const auto change = levelWith (effect, name) - dry;
            CAPTURE (effect);
            CAPTURE (name);

            if (name != "Duck under its key") // quiet until it has a key
                CHECK (std::abs (change) < 4.0f);
        }
}
