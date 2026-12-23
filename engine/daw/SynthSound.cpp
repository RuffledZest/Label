#include "daw/SynthSound.h"

namespace label::synth
{
namespace
{
    constexpr int numOscillators = 4, mostVoices = 8;

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> properties)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [key, value] : properties)
            o->setProperty (key, value);
        return o;
    }

    void turnOn (juce::CachedValue<bool>& on, bool value, te::AutomatableParameter& level, float usual)
    {
        on = value;
        // Through the parameter, which writes its state itself (and overwrites what is put there).
        // Undo turns the effect off again and leaves the level, which nobody hears then.
        if (value && level.getCurrentValue() <= 0.0f)
            level.setParameter (usual, juce::sendNotificationSync);
    }
}

juce::var describe (te::Plugin& plugin)
{
    auto* synth = dynamic_cast<te::FourOscPlugin*> (&plugin);
    if (synth == nullptr)
        return {};

    juce::Array<juce::var> waves, voices;
    for (auto* o : synth->oscParams)
    {
        waves.add (o->waveShapeValue.get());
        voices.add (o->voicesValue.get());
    }

    return object ({ { "waves", waves },
                     { "voices", voices },
                     { "filter", synth->filterTypeValue.get() },
                     { "slope", synth->filterSlopeValue.get() },
                     { "mode", synth->voiceModeValue.get() },
                     { "delayBeats", synth->delayValue.get() },
                     { "distortion", synth->distortionOnValue.get() },
                     { "chorus", synth->chorusOnValue.get() },
                     { "delay", synth->delayOnValue.get() },
                     { "reverb", synth->reverbOnValue.get() } });
}

juce::String set (te::Plugin& plugin, const juce::String& key, const juce::var& value)
{
    auto* synth = dynamic_cast<te::FourOscPlugin*> (&plugin);
    if (synth == nullptr)
        return plugin.getName() + " isn't the built-in synth.";
    if (! value.isInt() && ! value.isInt64() && ! value.isDouble() && ! value.isBool())
        return "The synth's " + key + " is a number, or on or off.";

    const auto number = (int) value;
    const auto oscillator = key.getLastCharacter() - '1';

    if (key.length() > 1 && oscillator >= 0 && oscillator < juce::jmin (numOscillators, synth->oscParams.size()))
    {
        auto& o = *synth->oscParams[oscillator];
        const auto what = key.dropLastCharacters (1);
        if (what == "wave")
        {
            o.waveShapeValue = juce::jlimit ((int) te::Oscillator::none, (int) te::Oscillator::noise, number);
            return {};
        }
        if (what == "voices")
        {
            o.voicesValue = juce::jlimit (1, mostVoices, number);
            return {};
        }
    }

    if (key == "filter")
        synth->filterTypeValue = juce::jlimit (0, 4, number); // off, low, high, band, notch
    else if (key == "slope")
        synth->filterSlopeValue = number >= 24 ? 24 : 12;
    else if (key == "mode")
        synth->voiceModeValue = juce::jlimit (0, 2, number); // mono, legato, poly
    else if (key == "delayBeats")
        synth->delayValue = juce::jlimit (0.125f, 4.0f, (float) value);
    else if (key == "distortion")
        turnOn (synth->distortionOnValue, (bool) value, *synth->distortion, 0.2f);
    else if (key == "chorus")
        turnOn (synth->chorusOnValue, (bool) value, *synth->chorusMix, 0.35f);
    else if (key == "delay")
        turnOn (synth->delayOnValue, (bool) value, *synth->delayMix, 0.2f);
    else if (key == "reverb")
    {
        // Its room has no size either until it is given one.
        if ((bool) value && synth->reverbMix->getCurrentValue() <= 0.0f && synth->reverbSize->getCurrentValue() <= 0.0f)
        {
            synth->reverbSize->setParameter (0.6f, juce::sendNotificationSync);
            synth->reverbWidth->setParameter (1.0f, juce::sendNotificationSync);
        }
        turnOn (synth->reverbOnValue, (bool) value, *synth->reverbMix, 0.2f);
    }
    else
        return "The synth has no " + key + ".";

    return {};
}
}
