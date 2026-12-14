// Effect presets (mixing step 2b, daw/Presets): save, list, load and apply an effect's settings;
// what a preset leaves out (this copy's id, bypass, window, automation); defaults for the rest.
#include "TestHelpers.h"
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
    const auto& sounds = instruments::presets();
    REQUIRE (sounds.size() >= 2);
    auto from = instruments::create (song->getEdit(), sounds[0].id);
    auto to = instruments::create (song->getEdit(), sounds[sounds.size() - 1].id);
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
